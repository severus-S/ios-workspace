import SwiftUI

struct LibraryView: View {
    private enum Shelf: String, CaseIterable, Identifiable {
        case favorites = "我的收藏"
        case history = "收听历史"
        var id: Self { self }
    }

    let api: APIClient
    @Environment(LibraryStore.self) private var library
    @Environment(AudioPlayerManager.self) private var player
    @State private var shelf = Shelf.favorites

    var body: some View {
        List {
            if let message = library.persistenceMessage {
                Section {
                    VStack(alignment: .leading, spacing: 8) {
                        Label(message, systemImage: "exclamationmark.circle")
                        Button("重试保存") { library.save() }.buttonStyle(.bordered)
                    }
                    .font(.subheadline)
                }
            }
            if let entry = library.latest {
                Section("继续收听") {
                    continueCard(entry)
                }
            }
            Section {
                shelfPicker
                switch shelf {
                case .favorites: favorites
                case .history: history
                }
            }
        }
        .listStyle(.insetGrouped)
        .navigationTitle("资料库")
        .navigationBarTitleDisplayMode(.large)
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                NavigationLink {
                    SettingsView(api: api)
                } label: {
                    Label("设置", systemImage: "gearshape")
                }
            }
        }
    }

    private var shelfPicker: some View {
        ViewThatFits(in: .horizontal) {
            Picker("资料库内容", selection: $shelf) {
                ForEach(Shelf.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            Picker("资料库内容", selection: $shelf) {
                ForEach(Shelf.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.menu)
        }
        .padding(.vertical, 5)
    }

    private func continueCard(_ entry: ListeningEntry) -> some View {
        VStack(alignment: .leading, spacing: 14) {
            NavigationLink {
                AlbumDetailView(api: api, seed: entry.album)
            } label: {
                HStack(alignment: .top, spacing: 13) {
                    ArtworkView(url: entry.album.artwork, radius: 11).frame(width: 66)
                    VStack(alignment: .leading, spacing: 5) {
                        Text(entry.album.title).font(.headline).lineLimit(2)
                        Text(entry.chapterTitle).font(.subheadline).foregroundStyle(.secondary).lineLimit(2)
                        Text("第 \(entry.lastChapterIdx) 集").font(.caption).foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            if entry.duration > 0 {
                VStack(alignment: .leading, spacing: 6) {
                    ProgressView(value: entry.fraction).accessibilityLabel("本集进度")
                    Text("本集剩余 \(clockText(max(0, entry.duration - entry.lastPositionSec)))")
                        .font(.caption.monospacedDigit())
                        .foregroundStyle(.secondary)
                }
            }
            Button {
                player.resume(entry)
            } label: {
                Label("继续收听", systemImage: "play.fill")
                    .frame(maxWidth: .infinity, minHeight: 32)
            }
            .buttonStyle(.glassProminent)
        }
        .padding(.vertical, 10)
    }

    @ViewBuilder
    private var favorites: some View {
        if library.favorites.isEmpty {
            ContentUnavailableView("暂无收藏", systemImage: "bookmark", description: Text("在专辑页收藏后，就能在这里找到。"))
        }
        ForEach(library.favorites) { album in
            NavigationLink {
                AlbumDetailView(api: api, seed: album)
            } label: {
                AlbumRow(album: album)
            }
            .swipeActions {
                Button(role: .destructive) { library.toggleFavorite(album) } label: {
                    Label("取消收藏", systemImage: "bookmark.slash")
                }
            }
        }
    }

    @ViewBuilder
    private var history: some View {
        if library.history.isEmpty {
            ContentUnavailableView("暂无收听历史", systemImage: "clock", description: Text("开始收听后，进度会保存在这台 iPhone。"))
        }
        ForEach(library.history) { entry in
            NavigationLink {
                AlbumDetailView(api: api, seed: entry.album)
            } label: {
                HStack(spacing: 13) {
                    ArtworkView(url: entry.album.artwork).frame(width: 52)
                    VStack(alignment: .leading, spacing: 5) {
                        Text(entry.album.title).font(.headline).lineLimit(2)
                        Text(entry.chapterTitle).font(.subheadline).foregroundStyle(.secondary).lineLimit(2)
                        Text(entry.updatedAt, format: .relative(presentation: .named))
                            .font(.caption).foregroundStyle(.secondary)
                    }
                }
                .padding(.vertical, 4)
            }
            .swipeActions {
                Button(role: .destructive) { library.deleteHistory(entry.id) } label: {
                    Label("删除记录", systemImage: "trash")
                }
            }
        }
    }
}

struct SettingsView: View {
    let api: APIClient
    @Environment(AudioPlayerManager.self) private var player
    @AppStorage(Preference.appearance) private var appearance = Appearance.dark
    @AppStorage(Preference.defaultRate) private var rate = 1.0
    @AppStorage(Preference.rewind) private var rewind = 15
    @AppStorage(Preference.forward) private var forward = 30
    @State private var clearing = false
    @State private var cleared = false

    var body: some View {
        Form {
            Section("外观") {
                Picker("外观模式", selection: $appearance) {
                    ForEach(Appearance.allCases) { Text($0.title).tag($0) }
                }
            }
            Section("播放") {
                Picker("默认倍速", selection: $rate) {
                    ForEach(Preference.rates, id: \.self) { Text(rateText($0)).tag($0) }
                }
                Picker("快退", selection: $rewind) { intervals }
                Picker("快进", selection: $forward) { intervals }
            }
            Section("存储") {
                Button("清理图片与章节目录缓存") {
                    clearing = true
                    Task {
                        URLCache.shared.removeAllCachedResponses()
                        await api.clearChapterCache()
                        clearing = false
                        cleared = true
                    }
                }
                .disabled(clearing)
            }
        }
        .navigationTitle("设置")
        .navigationBarTitleDisplayMode(.inline)
        .onChange(of: rate) { _, value in player.setRate(value) }
        .onChange(of: rewind) { _, _ in player.updateRemoteCommands() }
        .onChange(of: forward) { _, _ in player.updateRemoteCommands() }
        .alert("已清理缓存", isPresented: $cleared) { Button("好", role: .cancel) {} }
    }

    private var intervals: some View {
        ForEach(Preference.skipOptions, id: \.self) { Text("\($0) 秒").tag($0) }
    }
}
