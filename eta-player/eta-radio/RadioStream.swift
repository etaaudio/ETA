// A station's sound: fetched, freed of its song titles and decoded with macOS's own decoders, then written into a pipe that ETA's player reads (its decode.c).
// A lost connection is made again, and the pipe stays: the player plays silence meanwhile. SPDX-License-Identifier: MIT
import AudioToolbox
import Foundation

final class RadioStream: NSObject, URLSessionDataDelegate, @unchecked Sendable {
    enum News: Equatable {
        case ready(String)     // enough to start with; what it is, such as "MP3 44.1"
        case kbits(Int)        // what the station says its bitrate is
        case title(String)     // of the song; "" when the station doesn't say
        case lost, back        // it connects again; it is there again
        case over(String?)     // the player closed the pipe or stop() was called: nil; else why it can't go on
    }
    private let url: URL, agent: String, asks: UInt32, tell: @Sendable (News) -> Void
    private let q = DispatchQueue(label: "com.etaaudio.radio", qos: .userInitiated)   // all below, but the pool
    private var session: URLSession?, task: URLSessionDataTask?
    private var titles = radio_titles(), parser: AudioFileStreamID?, conv: AudioConverterRef?
    private var from = AudioStreamBasicDescription(), made: (rate: Double, bits: UInt32, exact: Bool)?   // made: stays when the station comes back with another format
    private var tries: UInt32 = 0, done = 0.0, said = false, away = false, ended = false, last = ""   // done: seconds since it was connected
    private var pack: (data: UnsafeRawPointer, all: UnsafePointer<AudioStreamPacketDescription>?, n: UInt32, i: UInt32) = (UnsafeRawPointer(bitPattern: 1)!, nil, 0, 0)
    private var one = UnsafeMutablePointer<AudioStreamPacketDescription>.allocate(capacity: 1)
    private var out = [UInt8](repeating: 0, count: 1 << 16)

    private let lock = NSCondition()   // the pool: decoded, on its way into the pipe
    private var pool = Data(), stopped = false, writing = false
    static let first = 2.0, most = 20.0, last = 10 as UInt32   // seconds before it starts, and at most; how often a station is asked in vain

    init(_ url: URL, agent: String, asks: UInt32 = RadioStream.last, tell: @escaping @Sendable (News) -> Void) { (self.url, self.agent, self.asks, self.tell) = (url, agent, asks, tell) }
    deinit { one.deallocate() }

    func start() {
        q.async { [self] in
            let c = URLSessionConfiguration.ephemeral
            c.timeoutIntervalForRequest = 11; c.timeoutIntervalForResource = 366 * 86400   // silent for so long: lost
            let o = OperationQueue(); o.underlyingQueue = q; o.maxConcurrentOperationCount = 1
            session = URLSession(configuration: c, delegate: self, delegateQueue: o)
            connect()
        }
    }
    func stop() { q.async { self.end(nil) } }

    private func connect() {
        guard !ended else { return }
        var r = URLRequest(url: url)
        r.setValue(agent, forHTTPHeaderField: "User-Agent"); r.setValue("1", forHTTPHeaderField: "Icy-MetaData")
        done = 0
        task = session?.dataTask(with: r); task?.resume()
    }
    private func end(_ why: String?) {
        guard !ended else { return }
        ended = true
        close(); session?.invalidateAndCancel(); session = nil
        lock.withLock { stopped = true; lock.broadcast() }
        tell(.over(why))
    }
    private func close() {
        task?.cancel(); task = nil
        if let parser { AudioFileStreamClose(parser) }; parser = nil
        if let conv { AudioConverterDispose(conv) }; conv = nil
    }
    private func again(_ why: String = "The station doesn't answer. Try again later, or choose another one.") {
        close()
        guard !ended else { return }
        if done > 30 { tries = 0 }   // it was well for a while
        guard tries < asks else { return end(why) }
        if !away, said { away = true; tell(.lost) }
        q.asyncAfter(deadline: .now() + .milliseconds(Int(radio_wait(tries)))) { self.connect() }
        tries += 1
    }
    /// A station that has played can answer so while its source connects again; one that hasn't is not there.
    private func refused(_ why: String) { if said { again(why) } else { end(why) } }

    // MARK: what comes in

    func urlSession(_ s: URLSession, dataTask: URLSessionDataTask, didReceive a: URLResponse, completionHandler ok: @escaping (URLSession.ResponseDisposition) -> Void) {
        guard dataTask === task, let h = a as? HTTPURLResponse else { return ok(.cancel) }
        if (400..<500).contains(h.statusCode), h.statusCode != 429 { ok(.cancel); return refused("This station isn't there any more.") }
        guard h.statusCode == 200 else { ok(.cancel); return again() }
        let kind = h.value(forHTTPHeaderField: "Content-Type")?.lowercased() ?? ""
        let type: AudioFileTypeID = kind.contains("aac") ? kAudioFileAAC_ADTSType : kind.contains("flac") ? kAudioFileFLACType : kind.contains("mpeg") && !kind.contains("url") || kind.contains("mp3") ? kAudioFileMP3Type : 0
        guard type != 0 else { ok(.cancel); return refused("ETA Player can't play this station's format. It plays MP3, AAC and FLAC.") }
        if let k = Self.kbits(h) { tell(.kbits(k)) }
        titles = radio_titles(); titles.every = h.value(forHTTPHeaderField: "icy-metaint").flatMap(UInt32.init) ?? 0
        let me = Unmanaged.passUnretained(self).toOpaque()   // the parser lives no longer than this
        AudioFileStreamOpen(me, { me, p, what, _ in
            if what == kAudioFileStreamProperty_ReadyToProducePackets { Unmanaged<RadioStream>.fromOpaque(me).takeUnretainedValue().ready(p) }
        }, { me, bytes, n, data, all in Unmanaged<RadioStream>.fromOpaque(me).takeUnretainedValue().packets(data, all, n, bytes) }, type, &parser)
        ok(.allow)
    }

    /// "icy-br: 128", or "icy-audio-info: bitrate=48;samplerate=48000;channels=2".
    static func kbits(_ h: HTTPURLResponse) -> Int? {
        let info = (h.value(forHTTPHeaderField: "icy-audio-info") ?? h.value(forHTTPHeaderField: "ice-audio-info") ?? "").split(separator: ";")
            .first { $0.trimmingCharacters(in: .whitespaces).hasPrefix("bitrate=") || $0.trimmingCharacters(in: .whitespaces).hasPrefix("ice-bitrate=") }?.split(separator: "=").last.map(String.init)
        return [h.value(forHTTPHeaderField: "icy-br"), info].compactMap { $0?.split(separator: ",").first.flatMap { Int($0.trimmingCharacters(in: .whitespaces)) } }.first { 8...9999 ~= $0 }
    }

    func urlSession(_ s: URLSession, dataTask: URLSessionDataTask, didReceive d: Data) {
        guard dataTask === task, let parser else { return }
        var b = [UInt8](d), news = false
        let n = radio_sound(&titles, &b, b.count, &news)
        if news {
            let t = withUnsafeBytes(of: titles.title) { r in let u = r.prefix { $0 != 0 }; return String(bytes: u, encoding: .utf8) ?? String(bytes: u, encoding: .isoLatin1) ?? "" }.trimmingCharacters(in: .whitespacesAndNewlines)
            if t != last { last = t; tell(.title(t)) }
        }
        if n > 0, AudioFileStreamParseBytes(parser, UInt32(n), b, []) != noErr, !ended { again() }
    }

    func urlSession(_ s: URLSession, task t: URLSessionTask, didCompleteWithError e: Error?) {
        guard t === task else { return }
        if (e as? URLError)?.code == .appTransportSecurityRequiresSecureConnection { return end("This station has no secure connection, so ETA Player doesn't play it.") }
        again()   // also when it ended by itself: a station has no end
    }

    // MARK: decoding

    private func ready(_ p: AudioFileStreamID) {
        var size = UInt32(MemoryLayout<AudioStreamBasicDescription>.size)
        AudioFileStreamGetProperty(p, kAudioFileStreamProperty_DataFormat, &size, &from)
        var more: UInt32 = 0   // AAC+ says what it is besides plain AAC: its best form comes first
        if AudioFileStreamGetPropertyInfo(p, kAudioFileStreamProperty_FormatList, &more, nil) == noErr, more >= UInt32(MemoryLayout<AudioFormatListItem>.stride) {
            var list = [AudioFormatListItem](repeating: AudioFormatListItem(), count: Int(more) / MemoryLayout<AudioFormatListItem>.stride)
            if AudioFileStreamGetProperty(p, kAudioFileStreamProperty_FormatList, &more, &list) == noErr, let f = list.first?.mASBD, f.mSampleRate > 0, f.mChannelsPerFrame <= 2 { from = f }
        }
        guard from.mSampleRate > 0, 1...2 ~= from.mChannelsPerFrame else { return end("This station isn't in stereo.") }
        let flac = from.mFormatID == kAudioFormatFLAC, bits: UInt32 = flac && from.mFormatFlags == kAppleLosslessFormatFlag_16BitSourceData ? 16 : 24
        if made == nil { made = (from.mSampleRate, bits, flac && from.mChannelsPerFrame == 2) }
        guard let made else { return }
        let b = 2 * made.bits / 8
        var to = AudioStreamBasicDescription(mSampleRate: made.rate, mFormatID: kAudioFormatLinearPCM, mFormatFlags: kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
                                             mBytesPerPacket: b, mFramesPerPacket: 1, mBytesPerFrame: b, mChannelsPerFrame: 2, mBitsPerChannel: made.bits, mReserved: 0)
        if let conv { AudioConverterDispose(conv) }; conv = nil
        guard AudioConverterNew(&from, &to, &conv) == noErr, let conv else { return end("ETA Player can't decode this station.") }
        var n: UInt32 = 0
        if AudioFileStreamGetPropertyInfo(p, kAudioFileStreamProperty_MagicCookieData, &n, nil) == noErr, n > 0 {
            var c = [UInt8](repeating: 0, count: Int(n))
            if AudioFileStreamGetProperty(p, kAudioFileStreamProperty_MagicCookieData, &n, &c) == noErr { AudioConverterSetProperty(conv, kAudioConverterDecompressionMagicCookie, n, c) }
        }
        if from.mChannelsPerFrame == 1 { var both: [Int32] = [0, 0]; AudioConverterSetProperty(conv, kAudioConverterChannelMap, 8, &both) }
    }

    private static let none: OSStatus = 1   // no more packets for now, which isn't the end
    private func packets(_ data: UnsafeRawPointer, _ all: UnsafePointer<AudioStreamPacketDescription>?, _ n: UInt32, _ bytes: UInt32) {
        guard let conv, let made, all != nil, n > 0 else { return }
        pack = (data, all, n, 0)
        let b = 2 * made.bits / 8, me = Unmanaged.passUnretained(self).toOpaque()
        while true {
            var frames = UInt32(out.count) / b
            let e = out.withUnsafeMutableBytes { o in
                var list = AudioBufferList(mNumberBuffers: 1, mBuffers: AudioBuffer(mNumberChannels: 2, mDataByteSize: frames * b, mData: o.baseAddress))
                return AudioConverterFillComplexBuffer(conv, { _, want, list, desc, me in Unmanaged<RadioStream>.fromOpaque(me!).takeUnretainedValue().next(want, list, desc) }, me, &frames, &list, nil)
            }
            if frames > 0 { done += Double(frames) / made.rate; put(Data(out[0..<Int(frames * b)]), made.rate * Double(b)) }
            if e != noErr || frames == 0 {
                if e != noErr, e != Self.none { AudioConverterReset(conv) }   // a broken packet: on with the next ones
                if e == noErr || e == Self.none || pack.i >= pack.n { return }
            }
        }
    }
    private func next(_ want: UnsafeMutablePointer<UInt32>, _ list: UnsafeMutablePointer<AudioBufferList>, _ desc: UnsafeMutablePointer<UnsafeMutablePointer<AudioStreamPacketDescription>?>?) -> OSStatus {
        guard pack.i < pack.n, let d = pack.all?[Int(pack.i)] else { want.pointee = 0; return Self.none }
        pack.i += 1; want.pointee = 1
        list.pointee.mBuffers = AudioBuffer(mNumberChannels: from.mChannelsPerFrame, mDataByteSize: d.mDataByteSize, mData: UnsafeMutableRawPointer(mutating: pack.data + Int(d.mStartOffset)))
        one.pointee = d; one.pointee.mStartOffset = 0; desc?.pointee = one
        return noErr
    }

    // MARK: into the pipe

    private func put(_ d: Data, _ perSecond: Double) {
        if away { away = false; tell(.back) }
        let n = lock.withLock {
            pool.append(d)
            let over = pool.count - Int(perSecond * Self.most)   // the player is paused, or slower than the station for days: what is oldest goes
            if over > 0 { let b = Int(perSecond / made!.rate); pool.removeFirst((over + b - 1) / b * b) }
            lock.broadcast()
            return pool.count
        }
        if !said, Double(n) >= perSecond * Self.first, let made {
            said = true
            let name = [kAudioFormatMPEGLayer3: "MP3", kAudioFormatMPEGLayer2: "MP2", kAudioFormatFLAC: "FLAC"][from.mFormatID] ?? "AAC", khz = String(format: "%g", from.mSampleRate / 1000)
            tell(.ready(made.exact ? "\(name) \(made.bits)/\(khz)" : "\(name) \(khz)"))
        }
    }

    /// After `ready`: writes the head and then the sound into `fd`, and closes it at the end. `open`: until the other side is there it is asked again.
    func write(to open: @escaping @Sendable () -> Int32?) {
        q.async { [self] in
            guard let made, !writing else { return }
            writing = true
            var head = [UInt8](repeating: 0, count: Int(RADIO_HEAD)); radio_head(&head, UInt32(made.rate), UInt8(made.bits), made.exact)
            let t = Thread { [self] in
                var fd: Int32?
                for _ in 0..<1500 where fd == nil && !lock.withLock({ stopped }) { fd = open(); if fd == nil { usleep(10_000) } }   // 15 seconds
                guard let fd else { return stop() }
                _ = fcntl(fd, F_SETFL, O_NONBLOCK); _ = fcntl(fd, F_SETNOSIGPIPE, 1)
                defer { Darwin.close(fd) }
                var d = Data(head)
                while true {
                    while !d.isEmpty {
                        if lock.withLock({ stopped }) { return }
                        let k = d.withUnsafeBytes { Darwin.write(fd, $0.baseAddress, $0.count) }
                        if k > 0 { d = d.dropFirst(k) } else if errno == EAGAIN { var f = pollfd(fd: fd, events: Int16(POLLOUT), revents: 0); poll(&f, 1, 200) } else if errno != EINTR { return stop() }   // the player has closed it
                    }
                    lock.lock()
                    while pool.isEmpty, !stopped { lock.wait() }
                    d = Data(pool.prefix(16384 * 6)); pool = Data(pool.dropFirst(d.count))   // whole frames of 4 and of 6 bytes
                    let no = stopped
                    lock.unlock()
                    if no { return }
                }
            }
            t.qualityOfService = .userInteractive; t.name = "radio"; t.start()
        }
    }
}
