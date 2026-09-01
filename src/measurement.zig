pub const Measurements = @This();

const std = @import("std");
const Allocator = std.mem.Allocator;
const global = @import("global.zig");

const Key = enum {
    GTK_INPUT,
    SURFACE_KEY_CALLBACK,
    RENDER_UPDATE_FRAME,
    RENDER_DRAW_FRAME_THREAD,
    GTK_SURFACE_REDRAW,
    RENDER_DRAW_FRAME_RENDERER,
    RENDER_DRAW_FRAME_RENDERER_DONE,
};

const Entry = struct {
    value: u8,
    timestamp_ns: i96,
};

surface_redraw: bool = false,
entries: std.EnumArray(Key, std.ArrayList(Entry)),

pub fn init(alloc: Allocator) !Measurements {
    var result: Measurements = .{
        .entries = .initUndefined(),
    };
    // Init enough capacity initially so we don't allocate later.
    for (std.enums.values(Key)) |v| {
        result.entries.set(v, try .initCapacity(
            alloc,
            10000,
        ));
    }
    return result;
}

pub fn add(self: *Measurements, key: Key, value: u8) !void {
    const io = global.io();
    const alloc = global.alloc();
    const timestamp = std.Io.Timestamp.now(io, std.Io.Clock.awake).toNanoseconds();
    const list = self.entries.getPtr(key);
    try list.append(alloc, .{
        .value = value,
        .timestamp_ns = timestamp,
    });
}

pub fn writeFiles(self: *Measurements) !void {
    inline for (@typeInfo(Key).@"enum".fields) |field| {
        try writeFile(self, @enumFromInt(field.value), try std.fmt.allocPrint(
            global.alloc(),
            "{s}.txt",
            .{field.name},
        ));
    }
}

fn writeFile(self: *Measurements, key: Key, file_path: []const u8) !void {
    const io = global.io();
    const file = try std.Io.Dir.cwd().createFile(io, file_path, .{});
    defer file.close(io);

    var buffer: [4096]u8 = undefined;
    var writer = file.writer(io, &buffer);
    const out = &writer.interface;

    const list = self.entries.getPtr(key);
    for (list.items, 0..) |entry, i| {
        try out.print("{d} {c} {d}\n", .{
            i,
            entry.value,
            entry.timestamp_ns,
        });
    }

    try out.flush();
}
