const std = @import("std");

const Color = enum {
    black,
    white,
};

const Entry = struct {
    color: Color,
    timestamp_ns: i96,
};

var interrupted = std.atomic.Value(bool).init(false);

fn handleSigInt(_: std.posix.SIG) callconv(.c) void {
    interrupted.store(true, .release);
}

// This program is supposed to run in a terminal, it reads a byte
// from the pty and in response toggles a region at the top left
// of the screen between black and white.
pub fn main(init: std.process.Init) !void {
    const io = init.io;

    // Install SIGINT handler.
    const action: std.posix.Sigaction = .{
        .handler = .{ .handler = handleSigInt },
        .mask = std.posix.sigemptyset(),
        .flags = 0,
    };
    std.posix.sigaction(std.posix.SIG.INT, &action, null);

    // Fixed-size storage for measurements.
    var entries: [100_000]Entry = undefined;
    var entry_count: usize = 0;

    // Setup input/output
    const stdin_fd = std.Io.File.stdin().handle;

    const stdout = std.Io.File.stdout();
    var buf: [1024]u8 = undefined;
    var w = stdout.writer(init.io, &buf);
    const writer: *std.Io.Writer = &w.interface;

    // Set initial state
    try writeColor(writer, .black);
    var state: Color = .black;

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

    while (!interrupted.load(.acquire)) {
        // Wait until stdin has something to read.
        var pollfds = [_]std.posix.pollfd{
            .{
                .fd = stdin_fd,
                .events = std.os.linux.POLL.IN,
                .revents = 0,
            },
        };

        // For some reason using std.posix.poll blocks our handler
        // for SIGINT. Not sure why?
        const poll_result = std.os.linux.poll(&pollfds, pollfds.len, -1);
        if (poll_result == 0)
            continue;

        if (interrupted.load(.acquire))
            break;

        if ((pollfds[0].revents & std.posix.POLL.IN) == 0)
            continue;

        // Read exactly one byte. The terminal should not send any escape
        // codes unprompted, so we don't need to filter out any bytes.
        var byte: [1]u8 = undefined;
        const n = try std.posix.read(stdin_fd, &byte);

        if (n == 0)
            break; // EOF

        // Take the timestamp immediately after read().
        const timestamp = std.Io.Timestamp.now(io, std.Io.Clock.awake).toNanoseconds();

        if (entry_count == entries.len)
            return error.BufferFull;

        // It doesn't actually matter here what byte we read.
        state = switch (state) {
            .black => .white,
            .white => .black,
        };

        try writeColor(writer, state);

        entries[entry_count] = .{
            .color = state,
            .timestamp_ns = timestamp,
        };
        entry_count += 1;
    }

    try writeToFile(io, entries[0..entry_count], "pty.txt");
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

fn writeToFile(io: std.Io, entries: []Entry, file_path: []const u8) !void {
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
