#!/bin/sh
DIR="$(dirname "$0")"
cd "$DIR"

# Use system PLATFORM variable, fallback to tg5040 if not set
[ -z "$PLATFORM" ] && PLATFORM="tg5040"

export LD_LIBRARY_PATH="$DIR:$DIR/bin:$DIR/bin/$PLATFORM:$LD_LIBRARY_PATH:/usr/bin"

# With its thread-safe PCM locking, alsa-lib leaves a lock held on some BlueALSA
# streams: the SDL audio thread then never runs (no sound over Bluetooth), and the
# close of the device waits for it (a hang on exit). Only the SDL audio thread
# drives the PCM, thus the locking gives nothing here. NextUI issue #810, PR #811.
export LIBASOUND_THREAD_SAFE=0

CPU_FREQ=/sys/devices/system/cpu/cpu0/cpufreq

# Save current CPU scaling state and restore on exit (including crash)
PREV_GOVERNOR=$(cat "$CPU_FREQ/scaling_governor")
PREV_MIN_FREQ=$(cat "$CPU_FREQ/scaling_min_freq")
PREV_MAX_FREQ=$(cat "$CPU_FREQ/scaling_max_freq")

restore_cpu() {
	echo "$PREV_GOVERNOR" > "$CPU_FREQ/scaling_governor"
	echo "$PREV_MIN_FREQ" > "$CPU_FREQ/scaling_min_freq"
	echo "$PREV_MAX_FREQ" > "$CPU_FREQ/scaling_max_freq"
}
trap restore_cpu EXIT

echo conservative > "$CPU_FREQ/scaling_governor"
cat "$CPU_FREQ/cpuinfo_min_freq" > "$CPU_FREQ/scaling_min_freq"
cat "$CPU_FREQ/cpuinfo_max_freq" > "$CPU_FREQ/scaling_max_freq"

# Restart hook: if the flag file is present when the app exits, launch it again.
# Used to bring the app back up after a self-update, and by ./dev install --run.
RESTART_FLAG_FILE=/tmp/nextui-music-player.restart
EXTRA_ARGS_FILE=/tmp/nextui-music-player.args

LOG_FILE="$LOGS_PATH/music-player.txt"

# Keeps the logs of the four runs before this one: music-player.txt.1 is the newest
rotate_logs() {
	for number in 3 2 1; do
		[ -e "$LOG_FILE.$number" ] && mv -f "$LOG_FILE.$number" "$LOG_FILE.$((number + 1))"
	done
	# A copy, not a move: a reader that follows the log keeps the same file
	[ -e "$LOG_FILE" ] && cp -f "$LOG_FILE" "$LOG_FILE.1"
}

while :; do
	rm -f "$RESTART_FLAG_FILE"
	set --
	if [ -f "$EXTRA_ARGS_FILE" ]; then
		while IFS= read -r arg || [ -n "$arg" ]; do
			set -- "$@" "$arg"
		done < "$EXTRA_ARGS_FILE"
		rm -f "$EXTRA_ARGS_FILE"
	fi
	rotate_logs
	"$DIR/bin/$PLATFORM/musicplayer.elf" "$@" > "$LOG_FILE" 2>&1

	[ -e "$RESTART_FLAG_FILE" ] || break
done
