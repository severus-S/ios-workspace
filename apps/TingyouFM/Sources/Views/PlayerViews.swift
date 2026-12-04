import SwiftUI

struct MiniPlayer: View {
    @Environment(AudioPlayerManager.self) private var player
    @Environment(\.tabViewBottomAccessoryPlacement) private var placement
    @AppStorage(Preference.forward) private var forward = 30
    let open: () -> Void

    var body: some View {
        if let selection = player.selection {
            HStack(spacing: placement == .inline ? 3 : 8) {
                Button(action: open) {
                    HStack(spacing: 8) {
                        ArtworkView(url: selection.album.artwork, radius: 7)
                            .frame(width: placement == .inline ? 29 : 38)
                        Text(selection.chapter.title)
                            .font(.subheadline.weight(.semibold))
                            .foregroundStyle(.primary)
                            .lineLimit(1)
                            .frame(maxWidth: .infinity, alignment: .leading)
                    }
                    .frame(minHeight: 44)
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("打开播放器，\(selection.chapter.title)")
                miniButton(player.wantsPlayback ? "暂停" : "播放",
                           symbol: player.wantsPlayback ? "pause.fill" : "play.fill", action: player.toggle)
                miniButton("快进 \(forward) 秒", symbol: "goforward.\(forward)") {
                    player.skip(forward)
                }
                .disabled(player.duration <= 0)
                .layoutPriority(1)
            }
            .padding(.leading, placement == .inline ? 7 : 9)
            .padding(.trailing, placement == .inline ? 2 : 5)
        }
    }

    private func miniButton(_ title: String, symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.body.weight(.semibold))
                .frame(minWidth: 44, minHeight: 44)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(title)
    }
}

struct FullPlayerView: View {
    @Environment(AudioPlayerManager.self) private var player
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @Environment(\.dismiss) private var dismiss
    @AppStorage(Preference.rewind) private var rewind = 15
    @AppStorage(Preference.forward) private var forward = 30
    @State private var showsChapters = false

    var body: some View {
        if let selection = player.selection {
            ScrollView {
                VStack(alignment: .leading, spacing: 23) {
                    HStack(spacing: 12) {
                        let output = player.audioOutput
                        Label(output.name, systemImage: output.symbol)
                            .font(.footnote.weight(.semibold))
                            .foregroundStyle(output.bluetoothID == nil ? Color.secondary : ListeningStyle.tint)
                            .lineLimit(2)
                            .accessibilityLabel(output.bluetoothID == nil ? "音频输出" : "蓝牙音频设备")
                            .accessibilityValue(output.name)
                        Spacer()
                        Button("关闭播放器", systemImage: "chevron.down") { dismiss() }
                            .labelStyle(.iconOnly)
                            .buttonStyle(.glass)
                            .controlSize(.large)
                    }
                    ArtworkView(url: selection.album.artwork, radius: 21)
                        .frame(maxWidth: 286)
                        .scaleEffect(player.isPlaying && !reduceMotion ? 1 : 0.94)
                        .shadow(color: .black.opacity(0.23), radius: 18, x: 0, y: 11)
                        .animation(reduceMotion ? nil : .spring(response: 0.44, dampingFraction: 0.76), value: player.isPlaying)
                        .frame(maxWidth: .infinity)
                        .padding(.horizontal, 16)
                    VStack(alignment: .leading, spacing: 7) {
                        Text(selection.album.title)
                            .font(.subheadline.weight(.medium)).foregroundStyle(.secondary)
                            .fixedSize(horizontal: false, vertical: true)
                        Text(selection.chapter.title)
                            .font(.title2.bold())
                            .fixedSize(horizontal: false, vertical: true)
                            .accessibilityAddTraits(.isHeader)
                        if player.isLoading || (player.wantsPlayback && !player.isPlaying) {
                            Text(player.isLoading ? "正在加载音频" : "正在缓冲")
                                .font(.caption).foregroundStyle(.secondary)
                                .redacted(reason: .placeholder)
                        }
                    }
                    Scrubber(position: player.position, duration: player.duration, commit: player.seek)
                        .id("\(selection.album.id):\(selection.chapter.index)")
                    transport
                    utilityControls
                    if let issue = player.issue {
                        VStack(alignment: .leading, spacing: 9) {
                            Label(issue, systemImage: "exclamationmark.circle")
                                .font(.subheadline)
                            Button("重试") { player.retryPlayback() }.buttonStyle(.bordered)
                        }
                        .accessibilityElement(children: .contain)
                    }
                }
                .frame(maxWidth: 460)
                .padding(.horizontal, 23)
                .padding(.top, 17)
                .padding(.bottom, 28)
                .frame(maxWidth: .infinity)
            }
            .background { backdrop(selection.album.artwork) }
            .sheet(isPresented: $showsChapters) { PlayerChaptersView() }
        }
    }

    private var transport: some View {
        GlassEffectContainer(spacing: 9) {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 9) { previous; backward; playPause; advance; next }
                VStack(spacing: 12) {
                    HStack(spacing: 16) { backward; playPause; advance }
                    HStack(spacing: 24) { previous; next }
                }
            }
        }
        .frame(maxWidth: .infinity)
    }

    private var previous: some View {
        transportButton("上一集", symbol: "backward.end.fill") { player.go(-1) }
            .disabled(!player.canGoBack)
    }

    private var backward: some View {
        transportButton("快退 \(rewind) 秒", symbol: "gobackward.\(rewind)") { player.skip(-rewind) }
            .disabled(player.duration <= 0)
    }

    private var playPause: some View {
        transportButton(player.wantsPlayback ? "暂停" : "播放",
                        symbol: player.wantsPlayback ? "pause.fill" : "play.fill",
                        prominent: true, action: player.toggle)
    }

    private var advance: some View {
        transportButton("快进 \(forward) 秒", symbol: "goforward.\(forward)") { player.skip(forward) }
            .disabled(player.duration <= 0)
    }

    private var next: some View {
        transportButton("下一集", symbol: "forward.end.fill") { player.go(1) }
            .disabled(!player.canGoForward)
    }

    private func transportButton(_ title: String, symbol: String, prominent: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font((prominent ? Font.title : .title3).weight(.semibold))
                .frame(minWidth: prominent ? 67 : 48, minHeight: prominent ? 67 : 48)
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .modifier(GlassControl(prominent: prominent))
        .accessibilityLabel(title)
    }

    private var utilityControls: some View {
        GlassEffectContainer(spacing: 9) {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 8) { speedMenu; sleepMenu; chaptersButton }
                VStack(spacing: 8) { speedMenu; sleepMenu; chaptersButton }
            }
        }
        .frame(maxWidth: .infinity)
    }

    private var speedMenu: some View {
        Menu {
            ForEach(Preference.rates, id: \.self) { rate in
                Button {
                    player.setRate(rate)
                } label: {
                    if player.rate == rate { Label(rateText(rate), systemImage: "checkmark") }
                    else { Text(rateText(rate)) }
                }
            }
        } label: {
            Text(rateText(player.rate)).font(.subheadline.weight(.semibold).monospacedDigit())
                .padding(.horizontal, 14).frame(minHeight: 44)
        }
        .buttonStyle(.glass)
        .accessibilityLabel("倍速")
        .accessibilityValue(rateText(player.rate))
    }

    private var sleepMenu: some View {
        Menu {
            ForEach(SleepChoice.allCases) { choice in
                Button {
                    player.setSleep(choice)
                } label: {
                    if choice == player.sleepChoice { Label(choice.title, systemImage: "checkmark") }
                    else { Text(choice.title) }
                }
            }
        } label: {
            Group {
                if let deadline = player.sleepDeadline {
                    TimelineView(.periodic(from: .now, by: 1)) { context in
                        Label(clockText(max(0, ceil(deadline.timeIntervalSince(context.date)))), systemImage: "moon.zzz.fill")
                            .monospacedDigit()
                    }
                } else if player.sleepChoice == .endOfChapter {
                    Label("播完本集", systemImage: "moon.zzz.fill")
                } else {
                    Label("定时", systemImage: "moon")
                }
            }
            .font(.subheadline.weight(.medium))
            .padding(.horizontal, 12)
            .frame(minHeight: 44)
        }
        .buttonStyle(.glass)
        .accessibilityHint("设置睡眠定时")
    }

    private var chaptersButton: some View {
        Button {
            showsChapters = true
        } label: {
            Label("章节", systemImage: "list.bullet")
                .font(.subheadline.weight(.medium))
                .padding(.horizontal, 12)
                .frame(minHeight: 44)
        }
        .buttonStyle(.glass)
    }

    private func backdrop(_ url: URL?) -> some View {
        GeometryReader { geometry in
            ZStack {
                ListeningStyle.surface
                if !reduceTransparency, let url {
                    ArtworkView(url: url, radius: 0)
                        .frame(width: geometry.size.width, height: geometry.size.height)
                        .scaleEffect(1.5)
                        .blur(radius: 76)
                    LinearGradient(
                        colors: [ListeningStyle.surface.opacity(0.63), ListeningStyle.surface.opacity(0.91), ListeningStyle.surface],
                        startPoint: .top, endPoint: .bottom
                    )
                }
            }
        }
        .ignoresSafeArea()
        .allowsHitTesting(false)
        .accessibilityHidden(true)
    }
}

private struct GlassControl: ViewModifier {
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @Environment(\.isEnabled) private var enabled
    let prominent: Bool

    func body(content: Content) -> some View {
        if reduceTransparency {
            content
                .background(ListeningStyle.elevated, in: .circle)
                .opacity(enabled ? 1 : 0.45)
        } else {
            content
                .glassEffect(.regular.tint(prominent ? ListeningStyle.tint.opacity(0.34) : nil).interactive(), in: .circle)
                .opacity(enabled ? 1 : 0.45)
        }
    }
}

private struct Scrubber: View {
    let position: Double
    let duration: Double
    let commit: (Double) -> Void
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var editing: Double?

    private var shown: Double { min(max(0, editing ?? position), max(0, duration)) }

    var body: some View {
        VStack(spacing: 1) {
            GeometryReader { geometry in
                let inset: CGFloat = 9
                let length = max(1, geometry.size.width - inset * 2)
                let fraction = duration > 0 ? shown / duration : 0
                let progress = length * CGFloat(fraction)
                let diameter: CGFloat = editing == nil ? 12 : 18
                ZStack(alignment: .leading) {
                    Capsule().fill(.primary.opacity(0.20)).frame(width: length)
                    Capsule().fill(ListeningStyle.tint).frame(width: progress)
                }
                .frame(height: editing == nil ? 5 : 8)
                .overlay(alignment: .leading) {
                    Circle()
                        .fill(ListeningStyle.tint)
                        .frame(width: diameter, height: diameter)
                        .offset(x: progress - diameter / 2)
                }
                .padding(.horizontal, inset)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { value in
                        guard duration > 0 else { return }
                        editing = Double(max(0, min(1, (value.location.x - inset) / length))) * duration
                    }
                    .onEnded { _ in
                        if let editing { commit(editing) }
                        editing = nil
                    }
                )
                .animation(reduceMotion ? nil : .spring(response: 0.25, dampingFraction: 0.8), value: editing != nil)
            }
            .frame(height: 44)
            .accessibilityRepresentation {
                Slider(
                    value: Binding(get: { shown }, set: commit),
                    in: 0...max(1, duration)
                )
                .accessibilityLabel("播放进度")
                .disabled(duration <= 0)
                .accessibilityValue(clockText(shown))
            }
            HStack {
                Text(clockText(shown))
                Spacer()
                if duration > 0 { Text("−\(clockText(max(0, duration - shown)))") }
            }
            .font(.caption.monospacedDigit())
            .foregroundStyle(.secondary)
            .accessibilityHidden(true)
        }
    }
}

private struct PlayerChaptersView: View {
    @Environment(AudioPlayerManager.self) private var player
    @Environment(\.dismiss) private var dismiss
    @AppStorage(Preference.descending) private var descending = false

    var body: some View {
        NavigationStack {
            ScrollViewReader { proxy in
                List {
                    if let selection = player.selection {
                        ChapterSections(
                            chapters: selection.chapters, descending: descending,
                            activeIndex: selection.chapter.index, showsPlayback: player.isPlaying,
                            select: { chapter in
                                player.start(selection.album, chapters: selection.chapters, chapter: chapter)
                                dismiss()
                            }
                        )
                    }
                }
                .listStyle(.plain)
                .navigationTitle("章节")
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .topBarLeading) {
                        Button("定位当前章节", systemImage: "scope") {
                            if let index = player.selection?.chapter.index { proxy.scrollTo(index, anchor: .center) }
                        }
                        .labelStyle(.iconOnly)
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        Button("完成") { dismiss() }
                    }
                }
            }
        }
        .presentationDetents([.medium, .large])
        .presentationDragIndicator(.visible)
    }
}
