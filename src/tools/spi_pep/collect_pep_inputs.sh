#!/system/bin/sh
# Collect everything needed to author SM8550 PEP data (run as root on sheng/Android).
#   adb push collect_pep_inputs.sh /data/local/tmp/
#   adb shell su -c "sh /data/local/tmp/collect_pep_inputs.sh"
#   adb pull /data/local/tmp/pep_inputs.tar
# Everything lands in /data/local/tmp/pep_inputs/ and is tarred at the end.

OUT=/data/local/tmp/pep_inputs
rm -rf "$OUT"
mkdir -p "$OUT"

mount -t debugfs none /sys/kernel/debug 2>/dev/null

# 1) clock tree: every clock name the firmware/mailbox actually exposes (-> CLOCK entries)
cat /sys/kernel/debug/clk/clk_summary > "$OUT/clk_summary.txt" 2>/dev/null

# 2) interconnect: node names + current bandwidth (-> BUSARB entries)
cat /sys/kernel/debug/interconnect/interconnect_summary > "$OUT/icc_summary.txt" 2>/dev/null
cat /sys/kernel/debug/icc/icc_summary >> "$OUT/icc_summary.txt" 2>/dev/null

# 3) regulators: name / parent-ish / min / max / always_on / state (-> PRRP + PPPP)
: > "$OUT/regulators.txt"
for r in /sys/class/regulator/regulator.*; do
  [ -d "$r" ] || continue
  echo "== ${r##*/}" >> "$OUT/regulators.txt"
  for f in name microvolts min_microvolts max_microvolts state num_users always_on suspend_mem_microvolts; do
    [ -f "$r/$f" ] && echo "  $f = $(cat "$r/$f" 2>/dev/null)" >> "$OUT/regulators.txt"
  done
  echo "  of_node = $(readlink "$r/of_node" 2>/dev/null)" >> "$OUT/regulators.txt"
done

# 4) CPU frequency plans per cluster (-> LDCV corner table)
: > "$OUT/cpufreq.txt"
for p in /sys/devices/system/cpu/cpufreq/policy*; do
  [ -d "$p" ] || continue
  echo "== ${p##*/}" >> "$OUT/cpufreq.txt"
  echo "  related_cpus = $(cat "$p/related_cpus" 2>/dev/null)" >> "$OUT/cpufreq.txt"
  echo "  available_freq = $(cat "$p/scaling_available_frequencies" 2>/dev/null)" >> "$OUT/cpufreq.txt"
  echo "  max = $(cat "$p/cpuinfo_max_freq" 2>/dev/null)  min = $(cat "$p/cpuinfo_min_freq" 2>/dev/null)" >> "$OUT/cpufreq.txt"
done

# 5) interrupts + RSC/PMIC/thermal runtime facts (-> PEP0._CRS + RSC base/drv id)
cat /proc/interrupts > "$OUT/interrupts.txt"
dmesg | grep -iE 'rpmh|cmd.db|cmddb|rsc|spmi|tsens|mpm|sm8550|socinfo|tcs' > "$OUT/dmesg_filtered.txt" 2>/dev/null

# 6) genpd / GDSC (-> FOOTSWITCH entries)
cat /sys/kernel/debug/pm_genpd/pm_genpd_summary > "$OUT/pm_genpd.txt" 2>/dev/null
ls /sys/kernel/debug/ > "$OUT/debugfs_ls.txt" 2>/dev/null

# 7) identity: kernel, firmware, SoC variant
uname -a > "$OUT/identity.txt"
getprop 2>/dev/null | grep -iE 'xbl|abl|firmware|boot\.|build\.fingerprint|product\.' >> "$OUT/identity.txt"
cat /sys/devices/soc0/machine /sys/devices/soc0/family /sys/devices/soc0/platform \
    /sys/devices/soc0/soc_id /sys/devices/soc0/revision >> "$OUT/identity.txt" 2>/dev/null

# 8) thermal zones (THTZ 用)
: > "$OUT/thermal.txt"
for z in /sys/class/thermal/thermal_zone*; do
  [ -d "$z" ] || continue
  echo "${z##*/} type=$(cat "$z/type" 2>/dev/null) temp=$(cat "$z/temp" 2>/dev/null)" >> "$OUT/thermal.txt"
done

# 9) cmd-db: locate the reserved-memory node, then try a raw read.
#    Authoritative RPMh "name -> address" table; NOT present in dump.dts.
: > "$OUT/cmd_db_loc.txt"
for d in /proc/device-tree/reserved-memory/*; do
  [ -d "$d" ] || continue
  c=$(tr -d '\0' < "$d/compatible" 2>/dev/null)
  case "$c" in
    *cmd-db*|*cmd_db*)
      echo "node=${d##*/} compatible=$c" >> "$OUT/cmd_db_loc.txt"
      # reg is big-endian 32-bit cells
      hexdump -C "$d/reg" >> "$OUT/cmd_db_loc.txt" 2>/dev/null
      ;;
  esac
done
# 需要把上面 reg 解出的 地址/长度 填进来再跑（或改用 cmd-db.c 加 printk）：
# dd if=/dev/mem of=$OUT/cmd_db.bin bs=1 skip=0xADDR count=0xSIZE 2>/dev/null

tar cf /data/local/tmp/pep_inputs.tar -C /data/local/tmp pep_inputs
echo "collected -> /data/local/tmp/pep_inputs.tar"
ls -l /data/local/tmp/pep_inputs
