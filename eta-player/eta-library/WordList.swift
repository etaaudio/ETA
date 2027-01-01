// Every different word of the library once, and the songs it is in, and the albums in order: searched on the graphics chip, or in C. SPDX-License-Identifier: MIT
import Metal

final class WordList: @unchecked Sendable {   // nothing changes after init but `out`, which has the lock
    let albums: Int, first: [Int]             // for each album, the number of its first song
    var songs: Int { first[albums] }
    var words: Int { starts.count - 1 }
    private let text: [UInt8], starts: [UInt32]             // the words one after the other
    private let songsOf: [UInt32], songsFrom: [UInt32]      // the same for the songs of each word
    private let chip: (text: MTLBuffer, starts: MTLBuffer, out: MTLBuffer)?
    private let lock = NSLock()
    /// The place of each album in each order: nothing is left to sort in a search.
    let place: [Order: [Album.ID: Int]]

    /// About half a second for 100,000 songs: not on the main thread.
    init(_ all: [Album], chip use: Bool? = nil) {
        var first = [0], text: [UInt8] = [], starts: [UInt32] = [0], hashes: [UInt32] = [], last: [UInt32] = []
        var table = [Int32](repeating: -1, count: 1 << 14), pairs: [(word: UInt32, song: UInt32)] = [], song: UInt32 = 0
        func add(_ w: UnsafeBufferPointer<UInt8>) {
            var h: UInt32 = 2_166_136_261
            for b in w { h = (h ^ UInt32(b)) &* 16_777_619 }
            var i = Int(h) & (table.count - 1), id = -1
            while table[i] >= 0 {
                let k = Int(table[i]), from = Int(starts[k])
                if hashes[k] == h, Int(starts[k + 1]) - from == w.count, text.withUnsafeBufferPointer({ memcmp($0.baseAddress! + from, w.baseAddress!, w.count) == 0 }) { id = k; break }
                i = (i + 1) & (table.count - 1)
            }
            if id < 0 {
                id = hashes.count
                table[i] = Int32(id); hashes.append(h); last.append(.max); text.append(contentsOf: w); starts.append(UInt32(text.count))
                if hashes.count * 2 > table.count {
                    table = [Int32](repeating: -1, count: table.count * 2)
                    for (k, h) in hashes.enumerated() { var i = Int(h) & (table.count - 1); while table[i] >= 0 { i = (i + 1) & (table.count - 1) }; table[i] = Int32(k) }
                }
            }
            if last[id] != song { last[id] = song; pairs.append((UInt32(id), song)) }
        }
        for a in all {
            for var t in a.text {
                t.withUTF8 { b in
                    var from = 0
                    for i in 0...b.count where i == b.count || b[i] == 32 || b[i] == 10 || b[i] == 9 { if i > from { add(UnsafeBufferPointer(rebasing: b[from..<i])) }; from = i + 1 }
                }
                song += 1
            }
            first.append(Int(song))
        }
        var from = [UInt32](repeating: 0, count: hashes.count + 1), of = [UInt32](repeating: 0, count: pairs.count)
        for p in pairs { from[Int(p.word) + 1] += 1 }
        for i in 0..<hashes.count { from[i + 1] += from[i] }
        var next = from
        for p in pairs { of[Int(next[Int(p.word)])] = p.song; next[Int(p.word)] += 1 }
        place = Dictionary(uniqueKeysWithValues: Order.allCases.map { o in (o, Dictionary(o.sort(all).enumerated().map { ($1.id, $0) }) { a, _ in a }) })
        self.albums = all.count; self.first = first; self.text = text; self.starts = starts; songsOf = of; songsFrom = from
        if use ?? (hashes.count >= Self.enough), !hashes.isEmpty, let d = Chip.it?.device, let t = d.makeBuffer(bytes: text, length: text.count), let s = d.makeBuffer(bytes: starts, length: starts.count * 4), let o = d.makeBuffer(length: hashes.count) { chip = (t, s, o) } else { chip = nil }
    }
    static let enough = 20_000   // fewer words, and C has them before the graphics chip has begun

    /// How many letters each song is away from having the word: 0, 1, 2, or 3 for more. nil: not a word for this, such as one with a space or an accent.
    func away(_ word: String) -> [UInt8]? {
        let w = Array(word.utf8)
        guard (1...32).contains(w.count), w.allSatisfy({ $0 > 32 && $0 < 127 }) else { return nil }
        var songs = [UInt8](repeating: 3, count: self.songs)
        func gather(_ near: UnsafePointer<UInt8>) {
            for i in 0..<words where near[i] < 3 { for k in Int(songsFrom[i])..<Int(songsFrom[i + 1]) { let s = Int(songsOf[k]); if near[i] < songs[s] { songs[s] = near[i] } } }
        }
        lock.lock(); defer { lock.unlock() }
        if let chip, Chip.it?.search(chip.text, chip.starts, chip.out, words, w) == true { gather(chip.out.contents().assumingMemoryBound(to: UInt8.self)) } else {
            var near = [UInt8](repeating: 3, count: words)
            eta_words_away(text, starts, words, w, w.count, &near)
            gather(near)
        }
        return songs
    }

    /// `eta_words_away` in Apple's language for the graphics chip, a thread for each word.
    private final class Chip: @unchecked Sendable {
        static let it = MTLCreateSystemDefaultDevice().flatMap { $0.hasUnifiedMemory ? Chip($0) : nil }
        let device: MTLDevice, queue: MTLCommandQueue, pipe: MTLComputePipelineState

        init?(_ d: MTLDevice) {
            guard let q = d.makeCommandQueue(), let f = try? d.makeLibrary(source: Self.source, options: nil).makeFunction(name: "away"), let p = try? d.makeComputePipelineState(function: f) else { return nil }
            device = d; queue = q; pipe = p
        }

        func search(_ text: MTLBuffer, _ starts: MTLBuffer, _ out: MTLBuffer, _ words: Int, _ w: [UInt8]) -> Bool {
            var letters = [UInt32](repeating: 0, count: 128), m = Int32(w.count)
            for (i, b) in w.enumerated() { letters[Int(b)] |= 1 << UInt32(i) }
            guard let c = queue.makeCommandBufferWithUnretainedReferences(), let e = c.makeComputeCommandEncoder() else { return false }
            e.setComputePipelineState(pipe)
            e.setBuffer(text, offset: 0, index: 0); e.setBuffer(starts, offset: 0, index: 1); e.setBuffer(out, offset: 0, index: 2)
            e.setBytes(letters, length: 512, index: 3); e.setBytes(&m, length: 4, index: 4)
            e.dispatchThreads(MTLSize(width: words, height: 1, depth: 1), threadsPerThreadgroup: MTLSize(width: pipe.maxTotalThreadsPerThreadgroup, height: 1, depth: 1))
            e.endEncoding(); c.commit(); c.waitUntilCompleted()
            return c.status == .completed
        }

        private static let source = """
        #include <metal_stdlib>
        using namespace metal;
        kernel void away(device const uchar *text [[buffer(0)]], device const uint *starts [[buffer(1)]], device uchar *out [[buffer(2)]],
                         constant uint *letters [[buffer(3)]], constant int &m [[buffer(4)]], uint word [[thread_position_in_grid]])
        {
            uint up = ~0u, down = 0, last = 1u << (m - 1);
            int now = m, best = m;
            for (uint i = starts[word]; i < starts[word + 1] && best; i++) {
                uint eq = text[i] < 128 ? letters[text[i]] : 0, v = eq | down, h = (((eq & up) + up) ^ up) | eq;
                uint right = down | ~(h | up), left = up & h;
                now += int((right & last) != 0) - int((left & last) != 0);
                best = min(best, now);
                right <<= 1; left <<= 1;
                up = left | ~(v | right); down = right & v;
            }
            out[word] = uchar(min(best, 3));
        }
        """
    }
}
