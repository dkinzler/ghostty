#!/bin/bash

case "$1" in
    kitty)
      command=(
        'kitty'
        './pty_writer'
      )
      files=("write.txt" "capture.txt")
      ;;
    alacritty)
      command=(
        'alacritty'
        '--command=./pty_writer'
      )
      files=("write.txt" "capture.txt")
      ;;
    ghostty)
      command=(
        '../zig-out/bin/ghostty'
        '--config-default-files=false'
        '--command=direct:./pty_writer'
      )
      files=("write.txt" "capture.txt")
      ;;
    *)
        echo "Error: unknown terminal '$1'" >&2
        exit 1
        ;;
esac

# run terminal and writer
# writer will wait 5 seconds before making changes, so that
# we have some time to move the terminal window to the top left
# of the screen
"${command[@]}" &

# only start screen capture once we have moved the terminal window
sleep 4

# run screen capture
./screen_capture/capture > capture.txt

# wait for all programs to write their output
sleep 1

python3 analyse.py "${files[@]}"
