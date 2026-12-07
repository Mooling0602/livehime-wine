#!/usr/bin/env bash
# Keep Wine's original Livehime entry untouched and manage a separate
# "PipeWire 显示器捕获" entry in the application menu.
#
# The generated entry is a copy of the Wine entry with a launcher in front of
# Exec.  It is the only file this script creates; the original Wine entry is
# never renamed or overwritten.
set -euo pipefail

LABEL='（PipeWire 显示器捕获）'
MARKER='X-Livehime-Wine-Fix=1'
GENERATED_NAME='livehime-pipewire.desktop'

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

if [ ! -d "$applications" ]; then
    echo "no application directory; nothing to do: $applications"
    exit 0
fi

generated="$applications/$GENERATED_NAME"
changed=0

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
        *"$LABEL") printf '%s' "$value" ;;
        *) printf '%s%s' "$value" "$LABEL" ;;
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

originals=()
while IFS= read -r -d '' file; do
    [ "$file" = "$generated" ] && continue
    grep -q '^StartupWMClass=livehime\.exe$' "$file" || continue
    grep -q '^Exec=.*wine' "$file" || continue
    if [ -n "$prefix" ]; then
        actual_prefix=$(entry_prefix "$file") || continue
        [ "$actual_prefix" = "$prefix" ] || continue
    fi
    originals+=("$file")
done < <(find "$applications" -type f -name '*.desktop' -print0 2>/dev/null | sort -z)

if [ "$action" = "install" ]; then
    template=
    for file in "${originals[@]}"; do
        template=$file
        break
    done

    if [ -z "$template" ]; then
        echo "no original Livehime Wine entry found under $applications" >&2
        echo "start Livehime once so Wine creates its menu entry, then rerun install" >&2
        exit 0
    fi

    launcher_field=$(desktop_quote "$launcher")
    tmp=$(mktemp "$generated.XXXXXX")
    saw_name=0
    saw_exec=0
    saw_comment=0

    if ! {
        printf '[Desktop Entry]\n'
        while IFS= read -r line || [ -n "$line" ]; do
            case "$line" in
                '[Desktop Entry]')
                    ;;
                Name=*|Name\[*\]=*)
                    key=${line%%=*}
                    value=${line#*=}
                    printf '%s=%s\n' "$key" "$(fix_name "$value")"
                    saw_name=1
                    ;;
                Comment=*|Comment\[*\]=*)
                    if [ "$saw_comment" -eq 0 ]; then
                        printf 'Comment=通过 PipeWire 显示器捕获运行；启动时自动启动 livehime-capture\n'
                        saw_comment=1
                    fi
                    ;;
                Exec=*)
                    rest=${line#Exec=}
                    case "$rest" in
                        "$launcher_field "*|"$launcher_field")
                            printf '%s\n' "$line"
                            ;;
                        *)
                            printf 'Exec=%s %s\n' "$launcher_field" "$rest"
                            ;;
                    esac
                    saw_exec=1
                    ;;
                NoDisplay=*|Hidden=*)
                    ;;
                X-Livehime-Wine-Fix=*|X-Livehime-Original=*)
                    ;;
                *)
                    printf '%s\n' "$line"
                    ;;
            esac
        done < "$template"
        if [ "$saw_name" -eq 0 ]; then
            printf 'Name=哔哩哔哩直播姬%s\n' "$LABEL"
        fi
        if [ "$saw_comment" -eq 0 ]; then
            printf 'Comment=通过 PipeWire 显示器捕获运行；启动时自动启动 livehime-capture\n'
        fi
        printf '%s\n' "$MARKER"
        printf 'X-Livehime-Original=%s\n' "$template"
    } > "$tmp"; then
        rm -f "$tmp"
        echo "failed to generate: $generated" >&2
        exit 1
    fi

    if [ "$saw_exec" -eq 0 ]; then
        rm -f "$tmp"
        echo "original entry has no Exec line: $template" >&2
        exit 1
    fi
    if command -v desktop-file-validate >/dev/null 2>&1; then
        desktop-file-validate "$tmp"
    fi

    if [ -f "$generated" ] && cmp -s "$tmp" "$generated"; then
        rm -f "$tmp"
        echo "unchanged: $generated"
    else
        chmod 644 "$tmp"
        mv "$tmp" "$generated"
        echo "generated: $generated"
        echo "  label: $(grep '^Name=' "$generated" | head -n 1 | cut -d= -f2-)"
        changed=1
    fi
else
    if [ -f "$generated" ]; then
        if grep -q "^$MARKER$" "$generated"; then
            rm -f "$generated"
            echo "removed generated entry: $generated"
            changed=1
        else
            echo "warning: $generated is not managed by livehime-desktop.sh; leaving it alone" >&2
        fi
    else
        echo "nothing to remove: $generated"
    fi
fi

if [ "$changed" -eq 1 ] && command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$applications" >/dev/null 2>&1 || true
fi
