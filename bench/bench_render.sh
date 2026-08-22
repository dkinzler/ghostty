#!/bin/bash

case "$1" in
    kitty)
      command=(
        'kitty'
        './pty_writer'
      )
      files=("input.txt" "pty.txt")
      ;;
    alacritty)
      command=(
        'alacritty'
        '--command=./pty_writer'
      )
      files=("input.txt" "pty.txt")
      ;;
    ghostty)
      command=(
        '../zig-out/bin/ghostty'
        '--config-default-files=false'
        '--command=direct:./pty_writer'
      )
      files=("input.txt" "apprt-keyevent.txt" "core-keycallback.txt" "pty.txt")
      ;;
    *)
        echo "Error: unknown terminal '$1'" >&2
        exit 1
        ;;
esac

# run terminal and writer
"${command[@]}" &

# wait for all programs to write their output
sleep 1

# python3 analyse.py "${files[@]}"
