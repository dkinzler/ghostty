#!/bin/bash

case "$1" in
    kitty)
      command=(
        'kitty'
        './pty_full'
      )
      files=("input.txt" "pty.txt" "capture.txt")
      ;;
    alacritty)
      command=(
        'alacritty'
        '--command=./pty_full'
      )
      files=("input.txt" "pty.txt" "capture.txt")
      ;;
    ghostty)
      command=(
        '/home/slartibartfast/Documents/ghostty/zig-out/bin/ghostty'
        '--config-default-files=false'
        '--command=direct:./pty_full'
      )
      files=("input.txt" "pty.txt" "capture.txt")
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

# run terminal, it will only make changes as input 
# bytes come in, so it is safe to run first
"${command[@]}" &

# we need some time to move the terminal window to
# the top left of the screen
sleep 4

# run screen capture
# note that both input generator and screen capture
# have the number of samples hardcoded as 1000 and will
# exit automatically after that
./screen_capture/capture > capture.txt &

# give screen capture some time to set up
sleep 1

# generate key events
sudo ./input_gen > input.txt

# give other programs some time to process last input
sleep 2

# kill the reader/writer, this will also close the terminal
pkill --signal SIGINT pty_full

# wait for reader/writer to write its output
sleep 1

python3 analyse.py "${files[@]}"
