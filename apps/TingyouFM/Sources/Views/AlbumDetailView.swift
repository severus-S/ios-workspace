import SwiftUI

struct AlbumDetailView: View {
    let api: APIClient
    let seed: Album
    @Environment(LibraryStore.self) private var library
    @Environment(AudioPlayerManager.self) private var player
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @AppStorage(Preference.descending) private var descending = false
    @State private var detail: Album?
    @State private var chapters: [Chapter]?
    @State private var detailError: String?
    @State private var chapterError: String?
    @State private var showsSummary = false

    private var album: Album { detail ?? seed }
    private var activeIndex: Int? {
        guard player.selection?.album.id == album.id else { return nil }
        return player.selection?.chapter.index
    }
    private var targetIndex: Int? { activeIndex ?? library.entry(for: album.id)?.lastChapterIdx }
    private var isFavorite: Bool { library.isFavorite(album) }

    var body: some View {
        ScrollViewReader { proxy in
            List {
                header.listRowInsets(EdgeInsets()).listRowSeparator(.hidden)
                if let summary = album.summary {
                    Section("简介") {
                        VStack(alignment: .leading, spacing: 8) {
                            Text(summary)
                                .font(.subheadline)
                                .foregroundStyle(.secondary)
                                .lineLimit(showsSummary ? nil : 4)
                            Button(showsSummary ? "收起简介" : "展开简介") { showsSummary.toggle() }
                                .font(.subheadline.weight(.medium))
                                .frame(minHeight: 44)
                                .buttonStyle(.plain)
                                .foregroundStyle(ListeningStyle.tint)
                        }
                        .padding(.vertical, 5)
                    }
                }
                if let detailError {
                    HStack {
                        Text("详情暂时无法更新").font(.footnote).foregroundStyle(.secondary)
                        Spacer()
                        Button("重试") { Task { await loadAlbum() } }
                            .accessibilityHint(detailError)
                    }
                }
                Section {
                    chapterTools(proxy)
                    if let chapterError {
                        RetryState(title: "暂时无法加载章节", symbol: "wifi.exclamationmark", message: chapterError) {
                            Task { await loadChapters() }
                        }
                    } else if let chapters, chapters.isEmpty {
                        RetryState(title: "暂无可播放章节", symbol: "book.closed", message: "可以稍后刷新章节目录。") {
                            Task { await loadChapters() }
                        }
                    } else if chapters == nil {
                        CatalogSkeleton()
                    }
                } header: {
                    Text("章节").accessibilityAddTraits(.isHeader)
                }
                if let chapters {
                    ChapterSections(
                        chapters: chapters, descending: descending, activeIndex: activeIndex,
                        showsPlayback: player.isPlaying, select: { chapter in
                            let entry = library.entry(for: album.id)
                            let position = entry?.lastChapterIdx == chapter.index ? entry?.lastPositionSec ?? 0 : 0
                            player.start(album, chapters: chapters, chapter: chapter, position: position)
                        }
                    )
                }
            }
            .listStyle(.plain)
            .navigationTitle("专辑")
            .navigationBarTitleDisplayMode(.inline)
        }
        .task { if detail == nil { await loadAlbum() } }
        .task { if chapters == nil { await loadChapters() } }
        .sensoryFeedback(.selection, trigger: isFavorite)
    }

    private var header: some View {
        VStack(spacing: 14) {
            ArtworkView(url: album.artwork ?? seed.artwork, radius: 17)
                .frame(maxWidth: 195)
                .padding(.bottom, 4)
            Text(album.title)
                .font(.title2.bold())
                .multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityAddTraits(.isHeader)
            let author = album.author?.nilIfBlank ?? seed.author?.nilIfBlank
            let teller = album.teller?.nilIfBlank ?? seed.teller?.nilIfBlank
            if let author { Text("作者 · \(author)").foregroundStyle(.secondary).font(.subheadline) }
            if let teller { Text("播音 · \(teller)").foregroundStyle(.secondary).font(.subheadline) }
            let labels = [album.cat?.nilIfBlank, album.type?.nilIfBlank, album.statusLabel].compactMap { $0 }
            if !labels.isEmpty {
                Text(labels.joined(separator: "  ·  "))
                    .font(.caption.weight(.medium))
                    .multilineTextAlignment(.center)
                    .padding(.horizontal, 11)
                    .padding(.vertical, 6)
                    .background(ListeningStyle.elevated, in: .capsule)
            }
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 10) { headerActions }
                VStack(spacing: 9) { headerActions }
            }
            .padding(.top, 4)
        }
        .padding(.horizontal, 20)
        .padding(.top, 20)
        .padding(.bottom, 24)
        .frame(maxWidth: .infinity)
        .background {
            if !reduceTransparency {
                GeometryReader { geometry in
                    ArtworkView(url: album.artwork ?? seed.artwork, radius: 0)
                        .frame(width: geometry.size.width, height: geometry.size.height)
                        .scaleEffect(1.3)
                        .blur(radius: 58)
                        .overlay {
                            LinearGradient(
                                colors: [ListeningStyle.surface.opacity(0.68), ListeningStyle.surface],
                                startPoint: .top, endPoint: .bottom
                            )
                        }
                }
                .clipped()
                .accessibilityHidden(true)
            }
        }
    }

    @ViewBuilder
    private var headerActions: some View {
        Button {
            startListening()
        } label: {
            Label(targetIndex == nil ? "播放" : "继续收听", systemImage: "play.fill")
                .multilineTextAlignment(.center)
                .frame(minHeight: 30)
        }
        .buttonStyle(.glassProminent)
        .disabled(chapters?.isEmpty != false || album.available == false)
        Button {
            library.toggleFavorite(album)
        } label: {
            Label(isFavorite ? "已收藏" : "收藏", systemImage: isFavorite ? "bookmark.fill" : "bookmark")
                .multilineTextAlignment(.center)
                .frame(minHeight: 30)
        }
        .buttonStyle(.glass)
        .accessibilityHint(isFavorite ? "轻点取消收藏" : "轻点收藏专辑")
    }

    private func chapterTools(_ proxy: ScrollViewProxy) -> some View {
        ViewThatFits(in: .horizontal) {
            HStack { orderButton; Spacer(); jumpButton(proxy) }
            VStack(alignment: .leading) { orderButton; jumpButton(proxy) }
        }
        .font(.subheadline.weight(.medium))
        .buttonStyle(.borderless)
        .listRowSeparator(.hidden)
    }

    private var orderButton: some View {
        Button { descending.toggle() } label: {
            Label(descending ? "倒序" : "正序", systemImage: "arrow.up.arrow.down")
                .frame(minHeight: 44)
        }
        .accessibilityHint(descending ? "轻点切换为正序" : "轻点切换为倒序")
    }

    private func jumpButton(_ proxy: ScrollViewProxy) -> some View {
        Button {
            guard let targetIndex else { return }
            withAnimation(reduceMotion ? nil : .spring(response: 0.4, dampingFraction: 0.87)) {
                proxy.scrollTo(targetIndex, anchor: .center)
            }
        } label: {
            Label("定位当前章节", systemImage: "scope").frame(minHeight: 44)
        }
        .disabled(targetIndex == nil || chapters?.contains(where: { $0.index == targetIndex }) != true)
    }

    private func startListening() {
        guard let chapters, let first = chapters.first else { return }
        let entry = library.entry(for: album.id)
        let chapter = chapters.first { $0.index == targetIndex } ?? first
        player.start(album, chapters: chapters, chapter: chapter,
                     position: entry?.lastChapterIdx == chapter.index ? entry?.lastPositionSec ?? 0 : 0)
    }

    private func loadAlbum() async {
        detailError = nil
        do {
            let result = try await api.album(seed.id)
            if !Task.isCancelled { detail = result }
        } catch {
            if !Task.isCancelled { detailError = error.localizedDescription }
        }
    }

    private func loadChapters() async {
        chapterError = nil
        do {
            let result = try await api.chapters(seed.id)
            if !Task.isCancelled { chapters = result }
        } catch {
            if !Task.isCancelled { chapterError = error.localizedDescription }
        }
    }
}

struct ChapterSections: View {
    private struct GroupedChapters: Identifiable {
        let id: Int
        let chapters: [Chapter]
    }

    let chapters: [Chapter]
    let descending: Bool
    let activeIndex: Int?
    let showsPlayback: Bool
    let select: (Chapter) -> Void

    private var blocks: [GroupedChapters] {
        let grouped = Dictionary(grouping: chapters) { (max(1, $0.index) - 1) / 50 }
        let keys = grouped.keys.sorted(by: descending ? (>) : (<))
        return keys.map {
            let items = grouped[$0] ?? []
            return GroupedChapters(id: $0, chapters: descending ? Array(items.reversed()) : items)
        }
    }

    var body: some View {
        ForEach(blocks) { block in
            Section("第 \(block.id * 50 + 1)–\(block.chapters.map(\.index).max() ?? (block.id + 1) * 50) 集") {
                ForEach(block.chapters, id: \.index) { chapter in
                    let isActive = activeIndex == chapter.index
                    Button {
                        select(chapter)
                    } label: {
                        HStack(spacing: 12) {
                            if isActive {
                                Image(systemName: showsPlayback ? "waveform" : "speaker.fill")
                                    .foregroundStyle(ListeningStyle.tint)
                                    .accessibilityHidden(true)
                            }
                            VStack(alignment: .leading, spacing: 5) {
                                Text(chapter.title)
                                    .font(.body.weight(isActive ? .semibold : .regular))
                                    .foregroundStyle(isActive ? ListeningStyle.tint : Color.primary)
                                if let duration = chapter.duration, duration > 0 {
                                    Text(clockText(Double(duration))).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                                }
                            }
                            Spacer(minLength: 0)
                        }
                        .frame(minHeight: 44)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .id(chapter.index)
                    .accessibilityLabel("第 \(chapter.index) 集，\(chapter.title)")
                    .accessibilityValue(isActive ? (showsPlayback ? "正在播放" : "当前章节") : "")
                }
            }
        }
    }
}
