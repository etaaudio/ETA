// Talking to etad, for ETA Player. SPDX-License-Identifier: MIT
import Foundation
import XPC

enum Etad {
    static let socketPath = "/var/run/eta/etad.sock"

    /// One command on the status socket: the JSON reply, or {"ok": false, "error": ...}.
    static func ask(_ cmd: String) -> [String: Any] {
        let fd = socket(AF_UNIX, SOCK_STREAM, 0)
        guard fd >= 0 else { return fail("no socket") }
        defer { close(fd) }
        var tv = timeval(tv_sec: 2, tv_usec: 0)
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
        var a = sockaddr_un()
        a.sun_family = sa_family_t(AF_UNIX)
        withUnsafeMutableBytes(of: &a.sun_path) { p in
            _ = socketPath.withCString { strlcpy(p.baseAddress!.assumingMemoryBound(to: CChar.self), $0, p.count) }
        }
        let ok = withUnsafePointer(to: &a) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
        }
        guard ok == 0 else { return fail("ETA's background service isn't running, or your account isn't an administrator") }
        _ = (cmd + "\n").withCString { write(fd, $0, strlen($0)) }
        var data = Data()
        var buf = [UInt8](repeating: 0, count: 65536)
        while true {
            let n = read(fd, &buf, buf.count)
            if n <= 0 { break }
            data.append(buf, count: n)
            if buf[n - 1] == 10 { break }
        }
        return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] ?? fail("ETA's background service didn't answer")
    }

    static func fail(_ e: String) -> [String: Any] { ["ok": false, "error": e] }

    /// Files for etad, which runs as _eta and can't open the user's by path; -1: can't be opened. Side by side: 200 on a NAS took 3 to 12 seconds one after another.
    static func opened(_ urls: [URL]) -> [(name: String, fd: Int32)] {
        var most = rlimit()   // an app may have 256 files open, and the library reads some too
        if getrlimit(RLIMIT_NOFILE, &most) == 0, most.rlim_cur < 4096 { most.rlim_cur = min(4096, most.rlim_max); setrlimit(RLIMIT_NOFILE, &most) }
        return sideBySide(urls) { ($0.lastPathComponent, Darwin.open($0.path, O_RDONLY)) }
    }

    /// Starts etad's player on these files, from queue index `start`, and closes them. Nil, or the error.
    static func play(_ queue: [(name: String, fd: Int32)], start: Int) -> String? {
        let m = xpc_dictionary_create(nil, nil, 0)
        xpc_dictionary_set_string(m, "type", "play_start")
        xpc_dictionary_set_string(m, "source", "file")
        xpc_dictionary_set_uint64(m, "start", UInt64(start))
        let files = xpc_array_create(nil, 0)
        for (name, fd) in queue {
            let f = xpc_dictionary_create(nil, nil, 0)
            if fd >= 0 { xpc_dictionary_set_fd(f, "fd", fd); close(fd) }   // XPC keeps its own copy
            xpc_dictionary_set_string(f, "name", name)
            xpc_array_append_value(files, f)   // one entry per track even if it failed, so indexes match
        }
        xpc_dictionary_set_value(m, "files", files)
        let c = xpc_connection_create_mach_service("com.etaaudio.etad.cli", nil, 0)
        xpc_connection_set_event_handler(c) { _ in }
        xpc_connection_resume(c)
        defer { xpc_connection_cancel(c) }
        let r = xpc_connection_send_message_with_reply_sync(c, m)
        guard xpc_get_type(r) == XPC_TYPE_DICTIONARY else { return "ETA's background service isn't running" }
        if let e = xpc_dictionary_get_string(r, "error") { return String(cString: e) }
        return nil
    }
}

func mmss(_ s: Double) -> String { s.isFinite && s > 0 ? String(format: "%d:%02d", Int(s) / 60, Int(s) % 60) : "0:00" }

/// `f` of each, 16 at a time, in the same order: a NAS answers many questions in the time of one.
func sideBySide<A, B>(_ all: [A], _ f: @escaping (A) -> B) -> [B] {
    var out = [B?](repeating: nil, count: all.count)
    out.withUnsafeMutableBufferPointer { o in
        nonisolated(unsafe) let o = o   // each its own place
        let q = OperationQueue()
        q.maxConcurrentOperationCount = 16; q.qualityOfService = .userInitiated
        for i in all.indices { q.addOperation { o[i] = f(all[i]) } }
        q.waitUntilAllOperationsAreFinished()
    }
    return out.map { $0! }
}
