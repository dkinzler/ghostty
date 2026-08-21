pub const Measurement = @This();

const std = @import("std");
const Allocator = std.mem.Allocator;

const Entry = struct {
    byte: u8,
    timestamp_ns: i96,
};

entries: std.ArrayList(Entry),

pub fn init(alloc: Allocator) !Measurement {
    const result: Measurement = .{
        .entries = try .initCapacity(alloc, 100_000),
    };
    return result;
}

pub fn add(self: *Measurement, io: std.Io, alloc: Allocator, byte: u8) !void {
    const timestamp = std.Io.Timestamp.now(io, std.Io.Clock.awake).toNanoseconds();
    try self.entries.append(alloc, .{
        .byte = byte,
        .timestamp_ns = timestamp,
    });
}

pub fn writeToFile(self: *Measurement, io: std.Io, file_path: []const u8) !void {
    // Write measurements after we're done.
    const file = try std.Io.Dir.cwd().createFile(io, file_path, .{});
    defer file.close(io);

    var buffer: [4096]u8 = undefined;
    var writer = file.writer(io, &buffer);
    const out = &writer.interface;

    for (self.entries.items, 0..) |entry, i| {
        if (std.ascii.isPrint(entry.byte)) {
            try out.print("{d} {c} {d}\n", .{
                i,
                entry.byte,
                entry.timestamp_ns,
            });
        } else {
            try out.print("{d} {d} {d}\n", .{
                i,
                entry.byte,
                entry.timestamp_ns,
            });
        }
    }

    try out.flush();
}
