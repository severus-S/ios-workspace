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
    @Environment(LibrarySync.self) private var sync
    @AppStorage(Preference.appearance) private var appearance = Appearance.dark
    @AppStorage(Preference.defaultRate) private var rate = 1.0
    @AppStorage(Preference.rewind) private var rewind = 15
    @AppStorage(Preference.forward) private var forward = 30
    @AppStorage(Preference.bluetoothAutoplay) private var bluetoothAutoplay = true
    @AppStorage(Preference.intro) private var intro = 0
    @AppStorage(Preference.outro) private var outro = 0
    @State private var choosesFolder = false
    @State private var confirmsUnlink = false
    @State private var folderSelectionError: String?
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
                Toggle("蓝牙连接时自动续播", isOn: $bluetoothAutoplay)
                    .accessibilityHint("打开 App 时，如果当前声音输出是蓝牙设备，则继续上次收听")
            }
            Section {
                Picker("跳过片头", selection: $intro) { segmentIntervals }
                Picker("跳过片尾", selection: $outro) { segmentIntervals }
            } header: {
                Text("自动跳过")
            } footer: {
                Text("对所有章节生效。短章节会缩短跳过时间。")
            }
            iCloudSection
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
        .onChange(of: intro) { _, _ in player.updateSegmentPreferences() }
        .onChange(of: outro) { _, _ in player.updateSegmentPreferences() }
        .sheet(isPresented: $choosesFolder) {
            SyncFolderPicker { folder in
                if let folder {
                    sync.link(folder)
                } else {
                    folderSelectionError = "系统未返回文件夹。请进入 iCloud Drive 中的一个子文件夹，再点「打开」。"
                }
                choosesFolder = false
            } onCancel: {
                choosesFolder = false
            }
        }
        .confirmationDialog("停止 iCloud 同步？", isPresented: $confirmsUnlink, titleVisibility: .visible) {
            Button("停止同步", role: .destructive) { sync.unlink() }
        } message: {
            Text("本机资料库和 iCloud Drive 上的同步文件都会保留。")
        }
        .alert("已清理缓存", isPresented: $cleared) { Button("好", role: .cancel) {} }
    }

    private var iCloudSection: some View {
        Section {
            if let folder = sync.folderName {
                LabeledContent("同步文件夹", value: folder)
            }
            if sync.isSyncing {
                ProgressView(sync.lastExchange == nil ? "正在检查文件夹并同步…" : "正在同步资料库…")
            } else if let message = folderSelectionError ?? sync.message {
                Text(message).font(.footnote).foregroundStyle(.secondary)
            } else if let date = sync.lastExchange {
                LabeledContent("最近合并") { Text(date, format: .relative(presentation: .named)) }
            }
            if sync.isLinked {
                Button("立即同步") { Task { await sync.syncNow() } }
                    .disabled(sync.isSyncing)
                Button("停止同步", role: .destructive) { confirmsUnlink = true }
            }
            Button(sync.isLinked ? "重新选择同步文件夹" : "选择 iCloud Drive 文件夹", systemImage: "icloud") {
                folderSelectionError = nil
                choosesFolder = true
            }
            .disabled(sync.isSyncing)
        } header: {
            Text("iCloud 同步")
        } footer: {
            Text("在「浏览 → iCloud Drive」点进一个文件夹，再点右上角「打开」。回到这里可查看文件夹名称和同步状态。其他设备请选择同一文件夹。")
        }
    }

    private var segmentIntervals: some View {
        ForEach(Preference.segmentOptions, id: \.self) { seconds in
            Text(seconds == 0 ? "关闭" : "\(seconds) 秒").tag(seconds)
        }
    }

    private var intervals: some View {
        ForEach(Preference.skipOptions, id: \.self) { Text("\($0) 秒").tag($0) }
    }
}
