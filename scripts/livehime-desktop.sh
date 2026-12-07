#!/usr/bin/env bash
# Rewrite the existing Wine-generated Livehime launcher in place so there is
# still only one application-menu entry.  The original file is kept next to it
# as <entry>.livehime-original and restored by "uninstall".
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
usage:
  livehime-desktop.sh install --launcher PATH [--prefix WINEPREFIX] [--applications DIR]
  livehime-desktop.sh uninstall [--prefix WINEPREFIX] [--applications DIR]
EOF
}

action=${1:-}
if [ "$#" -gt 0 ]; then
    shift
fi

launcher=
prefix=
applications=${XDG_DATA_HOME:-${HOME:?HOME is not set}/.local/share}/applications

while [ "$#" -gt 0 ]; do
    case "$1" in
        --launcher)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            launcher=$2
            shift 2
            ;;
        --prefix)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            prefix=$2
            shift 2
            ;;
        --applications)
            [ "$#" -ge 2 ] || { usage; exit 2; }
            applications=$2
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "unknown option: $1" >&2
            usage
            exit 2
            ;;
    esac
done

case "$action" in
    install)
        [ -n "$launcher" ] || { echo "install requires --launcher" >&2; exit 2; }
        [ -x "$launcher" ] || { echo "launcher is not executable: $launcher" >&2; exit 1; }
        ;;
    uninstall)
        ;;
    *)
        usage
        exit 2
        ;;
esac

[ -d "$applications" ] || {
    echo "no application directory; nothing to do: $applications"
    exit 0
}

desktop_quote() {
    local value=$1
    if [[ $value == *[[:space:]\"\$]* ]]; then
        value=${value//\\/\\\\}
        value=${value//\"/\\\"}
        value=${value//\$/\\$}
        printf '"%s"' "$value"
    else
        printf '%s' "$value"
    fi
}

fix_name() {
    local value=$1
    case "$value" in
        *'（PipeWire 显示器捕获）') printf '%s' "$value" ;;
        *'（Wine 修复版）')
            printf '%s（PipeWire 显示器捕获）' "${value%'（Wine 修复版）'}"
            ;;
        *) printf '%s（PipeWire 显示器捕获）' "$value" ;;
    esac
}

entry_prefix() {
    local line value
    line=$(grep -m1 '^Exec=' "$1") || return 1
    value=${line#*WINEPREFIX=}
    [ "$value" != "$line" ] || return 1
    if [[ $line == *'WINEPREFIX="'* ]]; then
        value=${value#\"}
        value=${value%%\"*}
    elif [[ $value == *'"'* ]]; then
        value=${value%%\"*}
    else
        value=${value%% *}
    fi
    printf '%s' "$value"
}

entries=()
while IFS= read -r -d '' file; do
    grep -q '^StartupWMClass=livehime\.exe$' "$file" || continue
    grep -q '^Exec=.*wine' "$file" || continue
    if [ -n "$prefix" ]; then
        actual_prefix=$(entry_prefix "$file") || continue
        [ "$actual_prefix" = "$prefix" ] || continue
    fi
    entries+=("$file")
done < <(find "$applications" -type f -name '*.desktop' -print0 2>/dev/null | sort -z)

if [ "${#entries[@]}" -eq 0 ]; then
    echo "no Livehime Wine desktop entry found under $applications"
    exit 0
fi

if [ "$action" = "install" ]; then
    launcher_field=$(desktop_quote "$launcher")
    for file in "${entries[@]}"; do
        grep -q '^\[Desktop Entry\]$' "$file" || {
            echo "not a desktop entry, skipping: $file" >&2
            continue
        }

        was_patched=0
        if grep -q '^X-Livehime-Wine-Fix=1$' "$file"; then
            was_patched=1
        fi

        backup="$file.livehime-original"
        # Refresh the backup if Wine regenerated the entry after a previous
        # install; the entry itself is the current original in that case.
        if [ "$was_patched" -eq 0 ] && { [ ! -e "$backup" ] || ! cmp -s "$file" "$backup"; }; then
            cp -a "$file" "$backup"
        fi

        tmp=$(mktemp "${file}.XXXXXX")
        if ! {
            saw_comment=0
            saw_marker=0
            while IFS= read -r line || [ -n "$line" ]; do
                case "$line" in
                    Name=*|Name\[*\]=*)
                        key=${line%%=*}
                        value=${line#*=}
                        printf '%s=%s\n' "$key" "$(fix_name "$value")"
                        ;;
                    Comment=*|Comment\[*\]=*)
                        printf 'Comment=通过 PipeWire 捕获屏幕，并自动启动 livehime-capture\n'
                        saw_comment=1
                        ;;
                    Exec=*)
                        rest=${line#Exec=}
                        if [[ $rest == "$launcher_field "* || $rest == "$launcher_field" ]]; then
                            printf '%s\n' "$line"
                        else
                            printf 'Exec=%s %s\n' "$launcher_field" "$rest"
                        fi
                        ;;
                    X-Livehime-Wine-Fix=1)
                        printf '%s\n' "$line"
                        saw_marker=1
                        ;;
                    *)
                        printf '%s\n' "$line"
                        ;;
                esac
            done < "$file"
            if [ "$saw_comment" -eq 0 ]; then
                printf 'Comment=通过 PipeWire 捕获屏幕，并自动启动 livehime-capture\n'
            fi
            if [ "$saw_marker" -eq 0 ]; then
                printf 'X-Livehime-Wine-Fix=1\n'
            fi
        } > "$tmp"; then
            rm -f "$tmp"
            echo "failed to rewrite: $file" >&2
            exit 1
        fi

        if command -v desktop-file-validate >/dev/null 2>&1; then
            desktop-file-validate "$tmp"
        fi
        chmod --reference="$file" "$tmp" 2>/dev/null || chmod 644 "$tmp"
        mv "$tmp" "$file"
        if [ "$was_patched" -eq 1 ]; then
            echo "updated: $file"
        else
            echo "patched: $file"
        fi
        echo "  label: $(grep '^Name=' "$file" | head -n 1 | cut -d= -f2-)"
    done
else
    for file in "${entries[@]}"; do
        backup="$file.livehime-original"
        if grep -q '^X-Livehime-Wine-Fix=1$' "$file" && [ -f "$backup" ]; then
            mv "$backup" "$file"
            echo "restored: $file"
        elif [ -f "$backup" ]; then
            echo "warning: entry is not marked by livehime-desktop.sh; leaving it alone" >&2
            echo "warning: backup kept at $backup" >&2
        elif grep -q '^X-Livehime-Wine-Fix=1$' "$file"; then
            echo "warning: no backup to restore for $file" >&2
        fi
    done
fi

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$applications" >/dev/null 2>&1 || true
fi
