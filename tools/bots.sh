#!/bin/bash
# =====================================================================
#  NEON PALMS bot tour: 34 automated bots, each plays one area or part
#  of the game, records problems (crashes, NaNs, things falling through
#  the world, people inside buildings or standing on the road, stuck
#  traffic, GL errors, missions that do not finish) and takes a
#  screenshot. Results: bots/out/summary.txt + bots/out/contact.png
#
#  usage: tools/bots.sh [game-binary] [parallel-jobs]
# =====================================================================
cd "$(dirname "$0")/.."
BIN=${1:-./neonpalms-dev}
JOBS=${2:-3}
OUT=bots/out
RES=${BOT_RES:-640x360}
mkdir -p "$OUT"
rm -f "$OUT"/*.rep "$OUT"/*.ppm "$OUT"/*.log

# name | arguments
BOTS=(
"01_downtown_noon|--test area --area 512,-60 --time 12 --frames 360"
"02_downtown_night|--test area --area 512,-60 --time 22 --frames 300"
"03_traffic_overhead|--test traffic --time 9 --frames 600"
"04_zebra_crossing|--test crossing --time 12 --frames 900"
"05_drive_city|--test drive --time 14 --frames 600"
"06_motorbike|--test bike --time 15 --frames 520"
"07_convertible|--test convertible --time 16 --frames 520"
"08_helicopter|--test heli --time 13 --frames 600"
"09_plane|--test plane --time 11 --frames 600"
"10_jet|--test jet --time 10 --frames 480"
"11_speedboat|--test boat --time 12 --frames 600"
"12_swimming|--test swim --time 13 --frames 300"
"13_parachute|--test para --time 12 --frames 500"
"14_beach_day|--test beachlife --time 13 --frames 420"
"15_beach_sunset|--test area --area 1380,100 --time 18.6 --frames 300"
"16_pier|--test area --area 1560,256 --time 16 --frames 300"
"17_port|--test area --area 850,-950 --time 10 --frames 300"
"18_airport|--test area --area -800,800 --time 15 --frames 300"
"19_suburbs|--test area --area 380,780 --time 16 --frames 300"
"20_mountain|--test area --area -1000,-850 --time 17 --frames 300"
"21_swamp|--test area --area -1380,180 --time 11 --frames 300"
"22_storm_night|--test area --area 512,-60 --time 21 --weather 3 --frames 300"
"23_police_chase|--test wanted --time 15 --frames 900"
"24_shootout|--test combat --time 11 --frames 600"
"25_mission_wheels|--test mission1 --time 14 --frames 2100"
"26_mission_house_rules|--test mission2 --time 16 --frames 1500"
"27_clothing_store|--test shop --time 12 --frames 40"
"28_menu_settings|--test pause --time 12 --frames 30"
"29_menu_story|--test story --time 12 --frames 30"
"30_title_screen|--test title --time 17 --frames 120"
"31_cafe_terrace|--test streetlife --time 15 --frames 600 --flag FAR"
"32_bus_stop|--test streetlife --time 9 --frames 930 --flag BUS"
"33_rain_umbrellas|--test area --area 512,-60 --time 13 --weather 2 --frames 420"
"34_dog_walkers|--test area --area 380,780 --time 16 --frames 420 --flag DOG"
)

run_bot() {
    local name="$1" args="$2"
    local start=$(date +%s)
    DISPLAY=${DISPLAY:-:99} LIBGL_ALWAYS_SOFTWARE=1 timeout 1500 "$BIN" $args --noaudio --res "$RES" \
        --shot "$OUT/$name.ppm" --report "$OUT/$name.rep" > "$OUT/$name.log" 2>&1
    local code=$?
    echo "exit=$code seconds=$(( $(date +%s) - start ))" >> "$OUT/$name.rep"
    echo "  done: $name (exit $code)"
}

echo "Running ${#BOTS[@]} bots, $JOBS at a time..."
i=0
for entry in "${BOTS[@]}"; do
    name="${entry%%|*}"
    args="${entry#*|}"
    run_bot "$name" "$args" &
    i=$((i + 1))
    if (( i % JOBS == 0 )); then wait; fi
done
wait
python3 tools/bots_report.py "$OUT"
