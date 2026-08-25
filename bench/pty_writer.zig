const std = @import("std");

const NUM_SAMPLES = 1000;
const DELAY = 50;

const Color = enum {
    black,
    white,
};

const Entry = struct {
    color: Color,
    timestamp_ns: i96,
};

pub fn main(init: std.process.Init) !void {
    const io = init.io;

    var entries: [NUM_SAMPLES]Entry = undefined;

    const stdout = std.Io.File.stdout();
    var buf: [1024]u8 = undefined;
    var w = stdout.writer(init.io, &buf);
    const writer: *std.Io.Writer = &w.interface;

    // Put terminal into raw mode.
    var termios = try std.posix.tcgetattr(std.posix.STDIN_FILENO);
    termios.lflag.ICANON = false;
    termios.lflag.ECHO = false;
    termios.cc[@intFromEnum(std.posix.V.MIN)] = 1;
    termios.cc[@intFromEnum(std.posix.V.TIME)] = 0;
    try std.posix.tcsetattr(
        std.posix.STDIN_FILENO,
        .NOW,
        termios,
    );

    // Set initial state
    try writeColor(writer, .black);
    var state: Color = .black;

    _ = try io.sleep(std.Io.Duration.fromSeconds(5), std.Io.Clock.awake);

    for (0..NUM_SAMPLES) |i| {
        const timestamp = std.Io.Timestamp.now(io, std.Io.Clock.awake).toNanoseconds();

        state = switch (state) {
            .black => .white,
            .white => .black,
        };

        try writeColor(writer, state);

        entries[i] = .{
            .color = state,
            .timestamp_ns = timestamp,
        };

        _ = try io.sleep(std.Io.Duration.fromMilliseconds(DELAY), std.Io.Clock.awake);
    }

    // Wait for other programs to catch the last state change
    _ = try io.sleep(std.Io.Duration.fromMilliseconds(1000), std.Io.Clock.awake);

    try writeToFile(io, &entries, "write.txt");
}

// sets a 10x10 block at the top-left corner of the terminal
// screen to the given color
pub fn writeColor(writer: *std.Io.Writer, color: Color) !void {
    // move cursor to position 1,1
    _ = try writer.writeAll("\x1b[1;1H");

    // set background color
    switch (color) {
        .black => _ = try writer.writeAll("\x1b[48;2;0;0;0m"),
        .white => _ = try writer.writeAll("\x1b[48;2;255;255;255m"),
    }

    // print spaces
    for (0..10) |_| {
        _ = try writer.writeAll("          \n");
    }

    try writer.flush();
}

pub fn writeToFile(io: std.Io, entries: []Entry, file_path: []const u8) !void {
    // Write measurements after we're done.
    const file = try std.Io.Dir.cwd().createFile(io, file_path, .{});
    defer file.close(io);

    var buffer: [4096]u8 = undefined;
    var writer = file.writer(io, &buffer);
    const out = &writer.interface;

    for (entries, 0..) |entry, i| {
        try out.print("{d} {s} {d}\n", .{
            i,
            @tagName(entry.color),
            entry.timestamp_ns,
        });
    }

    try out.flush();
}
