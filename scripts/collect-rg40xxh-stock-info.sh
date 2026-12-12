#!/bin/sh
# Read-only stock-firmware probe. Redirect stdout on the host to save a report.
# Does not change regulators, boot files, services, credentials or network setup.

echo 'Tater Tube RG40XX H stock hardware report'
date -u
uname -a
getconf GNU_LIBC_VERSION 2>/dev/null || true

echo
echo 'Device-tree identity, DRAM and panel properties'
tree=/sys/firmware/devicetree/base
[ -d "$tree" ] || tree=/proc/device-tree
if [ -d "$tree" ]; then
    for name in model compatible; do
        if [ -r "$tree/$name" ]; then
            printf '%s: ' "$name"
            tr '\000' ' ' <"$tree/$name"
            echo
        fi
    done
    find "$tree" -type f \( -name dram_type -o -name dram_clk \
        -o -name lcd_driver_name -o -name lcd_model_name \
        -o -name lcd_panel_name -o -name panel-name \) 2>/dev/null |
    while IFS= read -r property; do
        printf '%s: ' "${property#"$tree"/}"
        case "$property" in
            */dram_type|*/dram_clk) od -An -tx1 "$property" ;;
            *) tr '\000' ' ' <"$property"; echo ;;
        esac
    done
fi

echo
echo 'Regulator names and current voltages (read only)'
for regulator in /sys/class/regulator/regulator.* /sys/class/regulator/regulator[0-9]*; do
    [ -r "$regulator/name" ] || continue
    printf '%s: ' "${regulator##*/}"
    tr '\n' ' ' <"$regulator/name"
    if [ -r "$regulator/microvolts" ]; then
        printf ' microvolts='
        tr '\n' ' ' <"$regulator/microvolts"
    fi
    echo
done

echo
echo 'Relevant kernel boot messages'
dmesg 2>/dev/null | grep -Ei 'dram|lpddr|ddr[34]|lcd|panel|sunxi.disp' | head -n 100 || true
