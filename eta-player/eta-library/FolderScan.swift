// Finds and reads the songs of a folder, many at once, and gets past what hangs: for a NAS. SPDX-License-Identifier: MIT
import Foundation

/// Each folder to list and each file to read is a job of its own, and every worker takes the next one as soon as it is
/// free. Real threads, not GCD's: a hung read can't be cancelled, only left behind and replaced.
final class FolderScan<Item>: @unchecked Sendable {   // the queue and what is below it are guarded by `lock`
    /// unlisted: folders that couldn't be read. listed: those that were, as they are new or changed.
    /// dates: of every folder, to be given to the next scan; -1 for one to be listed then in any case.
    struct Found { var files: Set<String> = [], unlisted: [String] = [], listed: Set<String> = [], dates: [String: Double] = [:] }
    struct Away: Error {}   // the folder can't be reached, or stopped answering

    /// Thumbnails, recycle bins and snapshots that Synology, QNAP and others keep inside a share.
    private static var clutter: Set<String> { ["@eadir", "#recycle", "@recycle", "#snapshot", "@recently-snapshot", "$recycle.bin", "lost+found"] }

    private struct File { let path: String, changed: Double }
    private enum Job { case folder(String), file(File) }

    private let root: String, kinds: Set<String>, known: [String: Double], patience: Double, most: Int
    private let dates: [String: Double], inside: [String: (folders: [String], files: [String])]   // as the last scan left them
    private let read: @Sendable (URL, Double) -> Item?

    private let lock = NSCondition()
    private var folders: [String], files: [File] = [], next = 0
    private var running: [Int: (job: Job, since: Date)] = [:], ids = 0, leftBehind = 0, stopped = false, unwanted = false
    private var found = Found(), items: [Item] = [], done = 0, failed = false

    /// Reads the files whose date isn't the one in `known`. `read` returns nil if it can't; that file is tried again next
    /// time. `dates`: of the folders at the last scan. One that still has its date is not listed: what `known` and `dates`
    /// have in it is taken to be there. A folder's date changes when something in it is added, deleted or renamed, but not
    /// when a file is only written to: leave `dates` out to find those too. `patience`: seconds until a job counts as hung; a sleeping NAS disk needs about 15.
    /// Workers: twice the cores, as most of the time goes on waiting for the network. Measured with 3,000 songs over SMB
    /// with 5 ms delay on 8 cores: 8 workers 17 s, 16 10 s, 32 14 s.
    init(_ root: String, kinds: Set<String>, known: [String: Double], dates: [String: Double] = [:], patience: Double = 30,
         workers: Int = max(8, ProcessInfo.processInfo.activeProcessorCount * 2), read: @escaping @Sendable (URL, Double) -> Item?) {
        (self.root, self.kinds, self.known, self.patience, self.read) = (root, kinds, known, patience, read)
        (most, folders, self.dates) = (workers, [root], dates)
        var inside: [String: (folders: [String], files: [String])] = [:]
        if !dates.isEmpty {
            for d in dates.keys where d != root { inside[Self.parent(d), default: ([], [])].folders.append(d) }
            for f in known.keys { inside[Self.parent(f), default: ([], [])].files.append(f) }
        }
        self.inside = inside
    }

    /// Blocks: not for the main thread. `got` has the new items, how many files are read and how many there are to read,
    /// about five times a second; the last number grows while folders are still being listed.
    func run(_ got: ([Item], Int, Int) -> Void) throws -> Found {
        let disk = try self.disk()
        for _ in 0..<most { hire() }
        defer { lock.withLock { stopped = true; lock.broadcast() } }
        while true {
            let (new, read, all, failures, finished) = collect(for: 0.2)
            if !new.isEmpty { got(new, read, all) }
            let hung = lock.withLock { running.filter { -$0.value.since.timeIntervalSinceNow > patience }.map(\.key) }
            // A NAS that has just gone looks like files that can't be read
            if failures || !hung.isEmpty || finished, try self.disk() != disk { throw Away() }
            if finished { break }
            if lock.withLock({ unwanted }) { throw CancellationError() }
            guard replace(hung) else { throw Away() }
        }
        let f = lock.withLock { found }
        // An unmounted share can leave an empty folder behind
        if f.files.isEmpty, f.unlisted.isEmpty, !known.isEmpty { throw Away() }
        return f
    }

    /// Makes `run` end soon, with an error.
    func stop() { lock.withLock { unwanted = true } }

    /// The disk the folder is on: another one once a share is unmounted.
    private func disk() throws -> dev_t {
        let answer = Answer(), done = DispatchSemaphore(value: 0), root = root
        Thread.detachNewThread {   // with the NAS gone, even this can hang
            var s = stat()
            if stat(root, &s) == 0, s.st_mode & S_IFMT == S_IFDIR { answer.disk = s.st_dev }
            done.signal()
        }
        guard done.wait(timeout: .now() + patience) == .success, let d = answer.disk else { throw Away() }
        return d
    }

    private func hire() {
        let t = Thread { [self] in while work() {} }
        t.qualityOfService = dates.isEmpty ? .userInitiated : .utility   // looking for changes is in nobody's way
        t.start()
    }

    /// One job. False: this thread isn't needed any more.
    private func work() -> Bool {
        lock.lock()
        while !stopped, folders.isEmpty, next == files.count { lock.wait() }
        if stopped { lock.unlock(); return false }
        let job: Job
        // Half and half: the first songs show at once, and the total is still known early
        if next < files.count, folders.isEmpty || ids % 2 == 0 { job = .file(files[next]); next += 1 } else { job = .folder(folders.removeLast()) }
        ids += 1
        let id = ids
        running[id] = (job, Date())
        lock.unlock()

        var listed: (folders: [String], files: [File])?, item: Item?, date: Double?, same = false, began = Date().timeIntervalSince1970
        autoreleasepool {
            switch job {
            case .folder(let f):
                date = Self.date(f)   // before listing it: what comes in meanwhile is seen next time
                same = date.map { $0 > 0 && $0 == dates[f] } ?? false   // 0: the top of an exFAT disk has no date
                if !same { listed = list(f) }
            case .file(let f): item = read(URL(fileURLWithPath: f.path, isDirectory: false), f.changed)   // told, or it asks the NAS
            }
        }

        lock.lock()
        defer { lock.unlock() }
        guard running.removeValue(forKey: id) != nil else { return false }   // left behind meanwhile, and replaced
        if case .folder(let f) = job, same {
            let i = inside[f] ?? ([], [])
            folders += i.folders
            found.files.formUnion(i.files)
            found.dates[f] = date
        } else if case .folder(let f) = job, let l = listed {
            found.listed.insert(f)
            // Some disks count in whole seconds, so that a second change could hide; and a song still being copied doesn't change the folder when it is complete.
            let settled = date.map { $0 > 0 && abs($0 - began) > 3 } ?? false, copying = l.files.contains { abs($0.changed - began) < 60 }
            found.dates[f] = settled && !copying ? date : -1
            folders += l.folders
            files += l.files.filter { known[$0.path] != $0.changed }
            found.files.formUnion(l.files.map(\.path))
        } else if case .file = job, let item { items.append(item); done += 1 } else { fail(job) }
        lock.broadcast()
        return true
    }

    private func fail(_ job: Job) {
        failed = true
        switch job {
        case .folder(let f): found.unlisted.append(f); found.dates[f] = -1
        case .file(let f): done += 1; found.dates[Self.parent(f.path)] = -1   // so that it is tried again next time
        }
    }

    private static func parent(_ path: String) -> String { (path as NSString).deletingLastPathComponent }

    private static func date(_ folder: String) -> Double? {
        var s = stat()
        return stat(folder, &s) == 0 ? Double(s.st_mtimespec.tv_sec) + Double(s.st_mtimespec.tv_nsec) / 1e9 : nil
    }

    private func list(_ folder: String) -> ([String], [File])? {
        let keys: [URLResourceKey] = [.isDirectoryKey, .isRegularFileKey, .isSymbolicLinkKey, .contentModificationDateKey]   // come with the listing
        guard let all = try? FileManager.default.contentsOfDirectory(at: URL(fileURLWithPath: folder, isDirectory: true), includingPropertiesForKeys: keys,
                                                                     options: .skipsHiddenFiles) else { return nil }
        var dirs: [String] = [], files: [File] = []
        for u in all where !Self.clutter.contains(u.lastPathComponent.lowercased()) {
            guard var v = try? u.resourceValues(forKeys: Set(keys)) else { if access(folder, X_OK) != 0 { return nil }; continue }   // without permission for more than the names, nothing in it counts as gone
            if v.isSymbolicLink == true, kinds.contains(u.pathExtension.lowercased()), let to = try? u.resolvingSymlinksInPath().resourceValues(forKeys: Set(keys)), to.isRegularFile == true { v = to }
            let path = (folder as NSString).appendingPathComponent(u.lastPathComponent)
            if v.isDirectory == true { dirs.append(path) }
            if v.isRegularFile == true, kinds.contains(u.pathExtension.lowercased()) { files.append(File(path: path, changed: v.contentModificationDate?.timeIntervalSince1970 ?? 0)) }
        }
        return (dirs, files)
    }

    private func collect(for seconds: Double) -> (new: [Item], read: Int, all: Int, failures: Bool, finished: Bool) {
        lock.lock()
        defer { lock.unlock() }
        let end = Date().addingTimeInterval(seconds)
        var finished: Bool { folders.isEmpty && next == files.count && running.isEmpty }
        while !finished, lock.wait(until: end) {}
        defer { items = []; failed = false }
        return (items, done, files.count, failed, finished)
    }

    /// Counts these jobs as failed and puts new threads in place of theirs. False: too many hang.
    private func replace(_ hung: [Int]) -> Bool {
        lock.withLock {
            for id in hung {
                guard let r = running.removeValue(forKey: id) else { continue }   // it answered after all
                fail(r.job); leftBehind += 1; hire()
            }
            return leftBehind <= most * 2
        }
    }
}

private final class Answer: @unchecked Sendable { var disk: dev_t? }
