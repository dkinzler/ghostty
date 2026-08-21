#!/bin/bash

case "$1" in
    kitty)
      command=(
        'kitty'
        './pty_reader'
      )
      files=("input.txt" "pty.txt")
      ;;
    alacritty)
      command=(
        'alacritty'
        '--command=./pty_reader'
      )
      files=("input.txt" "pty.txt")
      ;;
    ghostty)
      command=(
        '../zig-out/bin/ghostty'
        '--config-default-files=false'
        '--command=direct:./pty_reader'
      )
      files=("input.txt" "apprt-keyevent.txt" "core-keycallback.txt" "pty.txt")
      ;;
    *)
        echo "Error: unknown terminal '$1'" >&2
        exit 1
        ;;
esac

# so we don't have to enter the password when running input_gen
# input_gen needs privileges to access /dev/uinput
# we could also "chmod 666 /dev/uinput", but would need to make sure
# to reset it later
sudo sleep 0

# run terminal and reader
"${command[@]}" &

# wait for terminal to launch and be ready
sleep 1

# generate key events
sudo ./input_gen > input.txt

# kill the reader, this will also close the terminal
pkill --signal SIGINT pty_reader

# wait for reader to write its output
sleep 1

python3 analyse.py "${files[@]}"
