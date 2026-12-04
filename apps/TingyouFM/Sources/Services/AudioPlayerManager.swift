import AVFoundation
import Foundation
import ImageIO
import MediaPlayer
import Observation
import UIKit

enum SleepChoice: Int, CaseIterable, Identifiable {
    case off = 0, fifteen = 15, thirty = 30, sixty = 60, endOfChapter = -1

    var id: Self { self }
    var title: String {
        switch self {
        case .off: "关闭"
        case .endOfChapter: "播完本集"
        default: "\(rawValue) 分钟"
        }
    }
}

@MainActor
@Observable
final class AudioPlayerManager {
    struct Selection {
        let album: Album
        let chapters: [Chapter]
        let offset: Int
        var chapter: Chapter { chapters[offset] }
    }

    struct AudioOutput: Equatable {
        let name: String
        let symbol: String
        let bluetoothID: String?
    }

    private let api: APIClient
    private let library: LibraryStore
    private let artworkSession: URLSession
    private let player = AVPlayer()
    @ObservationIgnored private var timeObserver: Any?
    @ObservationIgnored private var outroObserver: Any?
    @ObservationIgnored private var attemptedBluetoothAutoplay = false
    @ObservationIgnored private var requiredBluetoothID: String?
    @ObservationIgnored private var shouldSkipIntro = false
    @ObservationIgnored private var chapterEnded = false
    @ObservationIgnored private var timeControlObserver: NSKeyValueObservation?
    @ObservationIgnored private var itemObserver: NSKeyValueObservation?
    @ObservationIgnored private var notifications: [NSObjectProtocol] = []
    @ObservationIgnored private var itemNotifications: [NSObjectProtocol] = []
    @ObservationIgnored private var loadTask: Task<Void, Never>?
    @ObservationIgnored private var artworkTask: Task<Void, Never>?
    @ObservationIgnored private var timerTask: Task<Void, Never>?
    @ObservationIgnored private var artwork: MPMediaItemArtwork?
    @ObservationIgnored private var requestID = UUID()
    @ObservationIgnored private var failedEntry: ListeningEntry?
    @ObservationIgnored private var seekID = UUID()
    @ObservationIgnored private var playURL: URL?
    @ObservationIgnored private var pendingSeek = false
    @ObservationIgnored private var retried = false
    @ObservationIgnored private var interruptionResume = false
    @ObservationIgnored private var audioSessionActive = false
    @ObservationIgnored private var recordedPosition: Double?
    @ObservationIgnored private var recordedAt = ContinuousClock.now

    private(set) var selection: Selection?
    private(set) var position = 0.0
    private(set) var duration = 0.0
    private(set) var wantsPlayback = false
    private(set) var isPlaying = false
    private(set) var isLoading = false
    private(set) var issue: String?
    private(set) var rate: Double
    private(set) var sleepChoice = SleepChoice.off
    private(set) var sleepDeadline: Date?
    private(set) var chapterFeedback = 0
    private(set) var audioOutput = AudioOutput(name: "iPhone 扬声器", symbol: "speaker.wave.2", bluetoothID: nil)

    private var segments: PlaybackSegments {
        let defaults = UserDefaults.standard
        return PlaybackSegments(duration: duration, intro: defaults.integer(forKey: Preference.intro),
                                outro: defaults.integer(forKey: Preference.outro))
    }

    var canGoBack: Bool { (selection?.offset ?? 0) > 0 }
    var canGoForward: Bool {
        guard let selection else { return false }
        return selection.offset + 1 < selection.chapters.count
    }

    init(api: APIClient, library: LibraryStore, artworkSession: URLSession) {
        self.api = api
        self.library = library
        self.artworkSession = artworkSession
        let savedRate = UserDefaults.standard.double(forKey: Preference.defaultRate)
        rate = Preference.rates.contains(savedRate) ? savedRate : 1
        player.actionAtItemEnd = .pause
        observePlayback()
        installRemoteCommands()
    }

    func appDidBecomeActive() async {
        if !audioSessionActive { try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .spokenAudio) }
        updateAudioOutput()
        guard !attemptedBluetoothAutoplay else { return }
        let enabled = UserDefaults.standard.object(forKey: Preference.bluetoothAutoplay) as? Bool ?? true
        if enabled, audioOutput.bluetoothID == nil, library.latest != nil {
            do { try await Task.sleep(for: .milliseconds(600)) }
            catch { return }
            updateAudioOutput()
        }
        attemptedBluetoothAutoplay = true
        guard enabled, !wantsPlayback, !isLoading, let bluetoothID = audioOutput.bluetoothID,
              let entry = library.latest else { return }
        resume(entry, requiredBluetoothID: bluetoothID)
    }

    func restoreLast() async {
        guard selection == nil, loadTask == nil else { return }
        let savedID = UserDefaults.standard.string(forKey: Preference.lastAlbum).flatMap { Int64($0) }
        guard let entry = savedID.flatMap({ library.entry(for: $0) }) ?? library.latest else { return }
        let request = requestID
        guard let chapters = try? await api.chapters(entry.id),
              !Task.isCancelled, requestID == request, selection == nil, loadTask == nil,
              library.entry(for: entry.id) != nil else { return }
        prepare(entry.album, chapters: chapters, index: entry.lastChapterIdx, position: entry.lastPositionSec, autoplay: false)
    }

    func resume(_ entry: ListeningEntry) {
        resume(entry, requiredBluetoothID: nil)
    }

    private func resume(_ entry: ListeningEntry, requiredBluetoothID: String?) {
        self.requiredBluetoothID = requiredBluetoothID
        failedEntry = nil
        if selection?.album.id == entry.id, selection?.chapter.index == entry.lastChapterIdx {
            if entry.duration > 0, entry.lastPositionSec >= entry.duration - 0.25, canGoForward {
                go(1)
            } else {
                if !wantsPlayback, abs(position - entry.lastPositionSec) > 1 {
                    seek(to: entry.lastPositionSec)
                }
                requestPlayback()
            }
            return
        }
        capturePlayhead()
        persistProgress()
        let request = beginRequest()
        removeItem()
        interruptionResume = false
        wantsPlayback = true
        isLoading = true
        issue = nil
        updateNowPlaying()
        loadTask = Task { [weak self] in
            guard let self else { return }
            do {
                let chapters = try await api.chapters(entry.id)
                guard requestID == request, !Task.isCancelled else { return }
                loadTask = nil
                guard !chapters.isEmpty else { throw APIClient.Failure.unavailable }
                if entry.duration > 0, entry.lastPositionSec >= entry.duration - 0.25,
                   let current = chapters.firstIndex(where: { $0.index == entry.lastChapterIdx }),
                   chapters.indices.contains(current + 1) {
                    prepare(entry.album, chapters: chapters, index: chapters[current + 1].index, position: 0, autoplay: wantsPlayback)
                } else {
                    prepare(entry.album, chapters: chapters, index: entry.lastChapterIdx, position: entry.lastPositionSec, autoplay: wantsPlayback)
                }
            } catch {
                guard requestID == request, !Task.isCancelled else { return }
                loadTask = nil
                failedEntry = entry
                fail(error.localizedDescription)
            }
        }
    }

    func start(_ album: Album, chapters: [Chapter], chapter: Chapter, position: Double = 0) {
        requiredBluetoothID = nil
        if selection?.album.id == album.id, selection?.chapter.index == chapter.index {
            play()
            return
        }
        prepare(album, chapters: chapters, index: chapter.index, position: position, autoplay: true)
    }

    func toggle() {
        if wantsPlayback { pause() } else { play() }
    }

    func play() {
        requiredBluetoothID = nil
        requestPlayback()
    }

    private func requestPlayback() {
        guard selection != nil else { return }
        if let deadline = sleepDeadline, deadline <= .now {
            setSleep(.off)
        }
        if isLoading && (loadTask != nil || player.currentItem?.status == .unknown) {
            wantsPlayback = true
            updateNowPlaying()
            return
        }
        wantsPlayback = true
        let restart = chapterEnded || (duration > 0 && position >= duration - 0.25)
        if restart {
            chapterEnded = false
            shouldSkipIntro = true
            position = 0
        }
        if issue != nil || player.currentItem == nil {
            retried = false
            loadStream(excluding: nil)
        } else if player.currentItem?.status == .failed {
            recoverStream()
        } else if restart {
            shouldSkipIntro = false
            position = segments.intro
            seekCurrentItem(to: position)
        } else {
            startOutputIfReady()
        }
    }

    func pause() {
        pauseOutput()
        deactivateSession()
    }

    func clearIssue() { issue = nil }

    func retryPlayback() {
        if let failedEntry { resume(failedEntry) }
        else { play() }
    }

    func go(_ direction: Int) {
        guard let selection, selection.chapters.indices.contains(selection.offset + direction) else { return }
        let chapter = selection.chapters[selection.offset + direction]
        prepare(selection.album, chapters: selection.chapters, index: chapter.index, position: 0, autoplay: true)
    }

    func skip(_ seconds: Int) { seek(to: position + Double(seconds)) }

    func seek(to seconds: Double) {
        guard selection != nil, seconds.isFinite, duration > 0 else { return }
        let target = max(0, min(seconds, duration))
        shouldSkipIntro = false
        chapterEnded = false
        position = target
        if player.currentItem?.status == .readyToPlay {
            seekCurrentItem(to: target)
        } else {
            persistProgress()
            updateNowPlaying()
        }
    }

    func updateSegmentPreferences() {
        removeOutroObserver()
        guard player.currentItem?.status == .readyToPlay, let threshold = segments.outroStart else { return }
        let request = requestID
        outroObserver = player.addBoundaryTimeObserver(
            forTimes: [NSValue(time: CMTime(seconds: threshold, preferredTimescale: 600))], queue: .main
        ) { [weak self] in
            Task { @MainActor [weak self] in
                guard let self, requestID == request else { return }
                _ = skipOutroIfNeeded()
            }
        }
        _ = skipOutroIfNeeded()
    }

    private func removeOutroObserver() {
        guard let outroObserver else { return }
        player.removeTimeObserver(outroObserver)
        self.outroObserver = nil
    }

    @discardableResult
    private func skipOutroIfNeeded() -> Bool {
        guard wantsPlayback, !pendingSeek, !chapterEnded,
              player.currentItem?.status == .readyToPlay,
              let threshold = segments.outroStart,
              player.currentTime().seconds >= threshold else { return false }
        finishedChapter()
        return true
    }

    func setRate(_ newValue: Double) {
        guard Preference.rates.contains(newValue) else { return }
        rate = newValue
        if wantsPlayback, !pendingSeek, player.currentItem?.status == .readyToPlay {
            player.rate = Float(rate)
        }
        updateNowPlaying()
    }

    func setSleep(_ choice: SleepChoice) {
        timerTask?.cancel()
        timerTask = nil
        sleepChoice = choice
        sleepDeadline = nil
        guard choice.rawValue > 0 else { return }
        let seconds = choice.rawValue * 60
        let deadline = Date.now.addingTimeInterval(Double(seconds))
        sleepDeadline = deadline
        timerTask = Task { [weak self] in
            try? await Task.sleep(for: .seconds(seconds))
            guard !Task.isCancelled, let self, sleepDeadline == deadline else { return }
            expireSleepIfNeeded()
        }
    }

    func saveProgress() {
        capturePlayhead()
        persistProgress()
        library.save()
    }

    private func beginRequest() -> UUID {
        loadTask?.cancel()
        loadTask = nil
        requestID = UUID()
        return requestID
    }

    private func prepare(_ album: Album, chapters: [Chapter], index: Int, position saved: Double, autoplay: Bool) {
        guard let offset = chapters.firstIndex(where: { $0.index == index }) ?? chapters.indices.first else { return }
        capturePlayhead()
        persistProgress()
        _ = beginRequest()
        removeItem()
        let oldAlbum = selection?.album.id
        failedEntry = nil
        selection = Selection(album: album, chapters: chapters, offset: offset)
        duration = Double(max(0, chapters[offset].duration ?? 0))
        position = chapters[offset].index == index ? max(0, min(saved, duration > 0 ? duration : saved)) : 0
        recordedPosition = position
        shouldSkipIntro = position == 0
        chapterEnded = false
        wantsPlayback = autoplay
        interruptionResume = false
        isPlaying = false
        isLoading = autoplay
        retried = false
        issue = nil
        if autoplay { chapterFeedback += 1 }
        if oldAlbum != album.id {
            artwork = nil
            fetchArtwork(album)
        }
        updateNowPlaying()
        if autoplay {
            if duration > 0, position >= duration - 0.25 {
                position = 0
                shouldSkipIntro = true
            }
            loadStream(excluding: nil)
        }
    }

    private func loadStream(excluding previous: URL?) {
        guard let selection else { return }
        let request = beginRequest()
        removeItem()
        isLoading = true
        issue = nil
        updateNowPlaying()
        loadTask = Task { [weak self] in
            guard let self else { return }
            do {
                let url = try await api.playURL(albumID: selection.album.id, chapterIndex: selection.chapter.index)
                guard requestID == request, !Task.isCancelled else { return }
                loadTask = nil
                guard url.absoluteString != previous?.absoluteString else {
                    fail("播放地址暂时无法更新。请稍后再试。")
                    return
                }
                installItem(url, request: request)
            } catch {
                guard requestID == request, !Task.isCancelled else { return }
                loadTask = nil
                fail(error.localizedDescription)
            }
        }
    }

    private func installItem(_ url: URL, request: UUID) {
        let item = AVPlayerItem(url: url)
        playURL = url
        player.replaceCurrentItem(with: item)
        itemObserver = item.observe(\.status, options: [.initial, .new]) { [weak self] _, _ in
            Task { @MainActor [weak self] in self?.itemStatusChanged(request) }
        }
        let events = [
            AVPlayerItem.didPlayToEndTimeNotification,
            AVPlayerItem.failedToPlayToEndTimeNotification,
            AVPlayerItem.newErrorLogEntryNotification
        ]
        for name in events {
            let token = NotificationCenter.default.addObserver(forName: name, object: item, queue: .main) { [weak self] _ in
                Task { @MainActor [weak self] in
                    guard let self, requestID == request else { return }
                    switch name {
                    case AVPlayerItem.didPlayToEndTimeNotification:
                        finishedChapter()
                    case AVPlayerItem.failedToPlayToEndTimeNotification:
                        recoverStream()
                    default:
                        if player.currentItem?.errorLog()?.events.last?.errorStatusCode == 403 {
                            recoverStream()
                        }
                    }
                }
            }
            itemNotifications.append(token)
        }
    }

    private func removeItem() {
        removeOutroObserver()
        seekID = UUID()
        pendingSeek = false
        itemObserver = nil
        for token in itemNotifications { NotificationCenter.default.removeObserver(token) }
        itemNotifications.removeAll()
        player.pause()
        player.replaceCurrentItem(with: nil)
        playURL = nil
        isPlaying = false
    }

    private func itemStatusChanged(_ request: UUID) {
        guard requestID == request, let item = player.currentItem else { return }
        switch item.status {
        case .readyToPlay:
            let actual = item.duration.seconds
            if actual.isFinite, actual > 0 { duration = actual }
            isLoading = false
            updateSegmentPreferences()
            if position > 0 {
                position = duration > 0 ? min(position, duration) : position
                seekCurrentItem(to: position)
            } else {
                startOutputIfReady()
            }
        case .failed: recoverStream()
        case .unknown: break
        @unknown default: break
        }
    }

    private func seekCurrentItem(to target: Double) {
        let seek = UUID()
        seekID = seek
        pendingSeek = true
        player.seek(
            to: CMTime(seconds: target, preferredTimescale: 600),
            toleranceBefore: .zero, toleranceAfter: .zero
        ) { [weak self] completed in
            Task { @MainActor [weak self] in
                guard let self, seekID == seek else { return }
                pendingSeek = false
                if completed { position = target }
                persistProgress()
                startOutputIfReady()
            }
        }
        updateNowPlaying()
    }

    private func startOutputIfReady() {
        defer { updateNowPlaying() }
        guard wantsPlayback, !pendingSeek, player.currentItem?.status == .readyToPlay else { return }
        guard !skipOutroIfNeeded() else { return }
        if shouldSkipIntro {
            shouldSkipIntro = false
            if position == 0, segments.intro > 0 {
                position = segments.intro
                seekCurrentItem(to: position)
                return
            }
        }
        do {
            if let requiredBluetoothID, bluetoothPort()?.uid != requiredBluetoothID {
                pause()
                return
            }
            if !audioSessionActive {
                let session = AVAudioSession.sharedInstance()
                try session.setCategory(.playback, mode: .spokenAudio)
                try session.setActive(true)
                audioSessionActive = true
            }
            updateAudioOutput()
            if let requiredBluetoothID, audioOutput.bluetoothID != requiredBluetoothID {
                pause()
                return
            }
            requiredBluetoothID = nil
            player.playImmediately(atRate: Float(rate))
        } catch {
            fail("无法启动音频。请检查音频输出后重试。")
        }
    }

    private func recoverStream() {
        guard let failedURL = playURL else { return }
        guard !retried else {
            fail("音频暂时无法播放。请稍后重试。")
            return
        }
        retried = true
        persistProgress()
        loadStream(excluding: failedURL)
    }

    private func fail(_ message: String) {
        requiredBluetoothID = nil
        removeItem()
        wantsPlayback = false
        isLoading = false
        issue = message
        persistProgress()
        updateNowPlaying()
        deactivateSession()
    }

    private func pauseOutput() {
        requiredBluetoothID = nil
        capturePlayhead()
        interruptionResume = false
        wantsPlayback = false
        player.pause()
        isPlaying = false
        persistProgress()
        updateNowPlaying()
    }

    private func deactivateSession() {
        guard audioSessionActive else { return }
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        audioSessionActive = false
    }

    private func capturePlayhead() {
        guard !pendingSeek, !chapterEnded, player.currentItem?.status == .readyToPlay else { return }
        let current = player.currentTime().seconds
        if current.isFinite, current >= 0 { position = current }
    }

    private func finishedChapter() {
        guard !chapterEnded else { return }
        chapterEnded = true
        if duration > 0 { position = duration }
        persistProgress()
        if sleepChoice == .endOfChapter {
            setSleep(.off)
            pause()
        } else if expireSleepIfNeeded() {
            return
        } else if wantsPlayback, canGoForward {
            go(1)
        } else {
            pause()
        }
    }

    @discardableResult
    private func expireSleepIfNeeded() -> Bool {
        guard let deadline = sleepDeadline, deadline <= .now else { return false }
        setSleep(.off)
        pause()
        return true
    }

    private func persistProgress(allowFirstRecord: Bool = false) {
        guard let selection, recordedPosition != position
                || (allowFirstRecord && library.entry(for: selection.album.id)?.lastChapterIdx != selection.chapter.index)
        else { return }
        let current = position
        library.record(album: selection.album, chapter: selection.chapter, position: current, duration: duration)
        recordedPosition = current
        recordedAt = .now
    }

    private func observePlayback() {
        timeControlObserver = player.observe(\.timeControlStatus, options: [.new]) { [weak self] _, _ in
            Task { @MainActor [weak self] in
                guard let self else { return }
                let playing = player.timeControlStatus == .playing && wantsPlayback
                if playing && !isPlaying { persistProgress(allowFirstRecord: true) }
                isPlaying = playing
                updateNowPlaying()
            }
        }
        timeObserver = player.addPeriodicTimeObserver(
            forInterval: CMTime(seconds: 0.5, preferredTimescale: 600), queue: .main
        ) { [weak self] _ in
            Task { @MainActor [weak self] in
                guard let self, wantsPlayback, !pendingSeek, player.timeControlStatus == .playing else { return }
                guard !expireSleepIfNeeded(), !skipOutroIfNeeded() else { return }
                let current = player.currentTime().seconds
                guard current.isFinite, current >= 0 else { return }
                position = current
                if ContinuousClock.now - recordedAt >= .seconds(5) { persistProgress() }
            }
        }
        let session = AVAudioSession.sharedInstance()
        notifications.append(NotificationCenter.default.addObserver(
            forName: AVAudioSession.interruptionNotification, object: session, queue: .main
        ) { [weak self] note in
            let type = (note.userInfo?[AVAudioSessionInterruptionTypeKey] as? NSNumber)?.uintValue
            let options = (note.userInfo?[AVAudioSessionInterruptionOptionKey] as? NSNumber)?.uintValue ?? 0
            Task { @MainActor [weak self] in self?.handleInterruption(type, options: options) }
        })
        notifications.append(NotificationCenter.default.addObserver(
            forName: AVAudioSession.routeChangeNotification, object: session, queue: .main
        ) { [weak self] note in
            let reason = (note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? NSNumber)?.uintValue
            Task { @MainActor [weak self] in
                guard let self else { return }
                updateAudioOutput()
                if reason == AVAudioSession.RouteChangeReason.oldDeviceUnavailable.rawValue { pause() }
            }
        })
    }

    private func bluetoothPort() -> AVAudioSessionPortDescription? {
        AVAudioSession.sharedInstance().currentRoute.outputs.first {
            [.bluetoothA2DP, .bluetoothHFP, .bluetoothLE].contains($0.portType)
        }
    }

    private func updateAudioOutput() {
        if let bluetooth = bluetoothPort() {
            audioOutput = AudioOutput(name: bluetooth.portName, symbol: "headphones", bluetoothID: bluetooth.uid)
        } else if let port = AVAudioSession.sharedInstance().currentRoute.outputs.first {
            switch port.portType {
            case .airPlay: audioOutput = AudioOutput(name: port.portName, symbol: "airplay.audio", bluetoothID: nil)
            case .headphones: audioOutput = AudioOutput(name: "有线耳机", symbol: "headphones", bluetoothID: nil)
            case .builtInSpeaker, .builtInReceiver:
                audioOutput = AudioOutput(name: "iPhone 扬声器", symbol: "speaker.wave.2", bluetoothID: nil)
            default: audioOutput = AudioOutput(name: port.portName, symbol: "speaker.wave.2", bluetoothID: nil)
            }
        }
    }

    private func handleInterruption(_ type: UInt?, options: UInt) {
        switch type {
        case AVAudioSession.InterruptionType.began.rawValue:
            audioSessionActive = false
            let resume = wantsPlayback
            pauseOutput()
            interruptionResume = resume
        case AVAudioSession.InterruptionType.ended.rawValue:
            let resume = interruptionResume
            interruptionResume = false
            if resume, AVAudioSession.InterruptionOptions(rawValue: options).contains(.shouldResume) { play() }
        default: break
        }
    }

    private func fetchArtwork(_ album: Album) {
        artworkTask?.cancel()
        guard let url = album.artwork else { return }
        artworkTask = Task { [weak self, artworkSession] in
            guard let (data, response) = try? await artworkSession.data(from: url),
                  (response as? HTTPURLResponse)?.statusCode == 200,
                  let source = CGImageSourceCreateWithData(data as CFData, nil),
                  let image = CGImageSourceCreateThumbnailAtIndex(source, 0, [
                    kCGImageSourceCreateThumbnailFromImageAlways: true,
                    kCGImageSourceThumbnailMaxPixelSize: 512,
                    kCGImageSourceCreateThumbnailWithTransform: true
                  ] as CFDictionary),
                  let self, !Task.isCancelled, selection?.album.id == album.id
            else { return }
            let cover = UIImage(cgImage: image)
            artwork = MPMediaItemArtwork(boundsSize: cover.size) { _ in cover }
            updateNowPlaying()
        }
    }

    func updateRemoteCommands() {
        let commands = MPRemoteCommandCenter.shared()
        commands.playCommand.isEnabled = selection != nil
        commands.pauseCommand.isEnabled = selection != nil
        commands.togglePlayPauseCommand.isEnabled = selection != nil
        commands.previousTrackCommand.isEnabled = canGoBack
        commands.nextTrackCommand.isEnabled = canGoForward
        commands.skipBackwardCommand.isEnabled = duration > 0
        commands.skipForwardCommand.isEnabled = duration > 0
        commands.changePlaybackPositionCommand.isEnabled = duration > 0
        commands.skipBackwardCommand.preferredIntervals = [NSNumber(value: Preference.skipSeconds(Preference.rewind, fallback: 15))]
        commands.skipForwardCommand.preferredIntervals = [NSNumber(value: Preference.skipSeconds(Preference.forward, fallback: 30))]
    }

    private func updateNowPlaying() {
        updateRemoteCommands()
        guard let selection else {
            MPNowPlayingInfoCenter.default().nowPlayingInfo = nil
            return
        }
        var info: [String: Any] = [
            MPMediaItemPropertyTitle: selection.chapter.title,
            MPMediaItemPropertyAlbumTitle: selection.album.title,
            MPNowPlayingInfoPropertyElapsedPlaybackTime: position,
            MPNowPlayingInfoPropertyPlaybackRate: isPlaying ? rate : 0.0,
            MPNowPlayingInfoPropertyDefaultPlaybackRate: rate,
            MPNowPlayingInfoPropertyMediaType: MPNowPlayingInfoMediaType.audio.rawValue
        ]
        if let teller = selection.album.teller?.nilIfBlank { info[MPMediaItemPropertyArtist] = teller }
        if duration > 0 { info[MPMediaItemPropertyPlaybackDuration] = duration }
        if let artwork { info[MPMediaItemPropertyArtwork] = artwork }
        MPNowPlayingInfoCenter.default().nowPlayingInfo = info
    }

    private func installRemoteCommands() {
        let commands = MPRemoteCommandCenter.shared()
        register(commands.playCommand) { $0.play() }
        register(commands.pauseCommand) { $0.pause() }
        register(commands.togglePlayPauseCommand) { $0.toggle() }
        register(commands.previousTrackCommand) { $0.go(-1) }
        register(commands.nextTrackCommand) { $0.go(1) }
        register(commands.skipBackwardCommand) { $0.skip(-Preference.skipSeconds(Preference.rewind, fallback: 15)) }
        register(commands.skipForwardCommand) { $0.skip(Preference.skipSeconds(Preference.forward, fallback: 30)) }
        _ = commands.changePlaybackPositionCommand.addTarget { [weak self] event in
            guard let seconds = (event as? MPChangePlaybackPositionCommandEvent)?.positionTime else { return .commandFailed }
            Task { @MainActor [weak self] in self?.seek(to: seconds) }
            return .success
        }
        updateRemoteCommands()
    }

    private func register(_ command: MPRemoteCommand, action: @escaping @MainActor (AudioPlayerManager) -> Void) {
        _ = command.addTarget { [weak self] _ in
            Task { @MainActor [weak self] in
                guard let self, selection != nil else { return }
                action(self)
            }
            return .success
        }
    }
}
