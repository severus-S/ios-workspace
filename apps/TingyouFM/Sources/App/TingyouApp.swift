import SwiftUI

enum Appearance: String, CaseIterable, Identifiable {
    case dark, system, light

    var id: Self { self }
    var title: String {
        switch self {
        case .dark: "深色"
        case .system: "跟随系统"
        case .light: "浅色"
        }
    }

    var colorScheme: ColorScheme? {
        switch self {
        case .dark: .dark
        case .light: .light
        case .system: nil
        }
    }
}

@main
@MainActor
struct TingyouApp: App {
    @AppStorage(Preference.appearance) private var appearance = Appearance.dark
    @Environment(\.scenePhase) private var scenePhase
    @State private var library: LibraryStore
    @State private var player: AudioPlayerManager
    @State private var sync: LibrarySync
    private let api: APIClient
    private let imageSession: URLSession

    init() {
        let cache = URLCache(memoryCapacity: 50 * 1024 * 1024, diskCapacity: 200 * 1024 * 1024)
        URLCache.shared = cache
        let images = URLSessionConfiguration.default
        images.urlCache = cache
        images.httpShouldSetCookies = false
        let imageSession = URLSession(configuration: images)
        self.imageSession = imageSession
        let network = URLSessionConfiguration.ephemeral
        network.httpShouldSetCookies = false
        network.urlCache = nil
        let api = APIClient(session: URLSession(configuration: network))
        let library = LibraryStore()
        self.api = api
        _library = State(initialValue: library)
        _sync = State(initialValue: LibrarySync(library: library))
        _player = State(initialValue: AudioPlayerManager(api: api, library: library, artworkSession: imageSession))
    }

    var body: some Scene {
        WindowGroup {
            RootView(api: api)
                .environment(library)
                .environment(player)
                .environment(sync)
                .tint(ListeningStyle.tint)
                .asyncImageURLSession(imageSession)
                .preferredColorScheme(appearance.colorScheme)
                .task(id: scenePhase) {
                    guard scenePhase == .active else { return }
                    await player.appDidBecomeActive()
                    await player.restoreLast()
                }
                .task(id: scenePhase) {
                    if scenePhase == .active { await sync.refreshWhileActive() }
                }
                .onReceive(NotificationCenter.default.publisher(for: .NSUbiquityIdentityDidChange)) { _ in
                    sync.iCloudAccountDidChange()
                }
        }
        .onChange(of: scenePhase) { _, phase in
            if phase == .background {
                player.saveProgress()
                Task { await sync.syncNow() }
            }
        }
    }
}

struct RootView: View {
    private enum Destination: Hashable { case discover, library, search }

    let api: APIClient
    @Environment(AudioPlayerManager.self) private var player
    @State private var tab = Destination.library
    @State private var hasOpenedDiscover = false
    @State private var showsPlayer = false

    var body: some View {
        TabView(selection: $tab) {
            Tab("发现", systemImage: "sparkle.magnifyingglass", value: .discover) {
                if hasOpenedDiscover || tab == .discover {
                    NavigationStack { DiscoverView(api: api) }
                }
            }
            Tab("资料库", systemImage: "books.vertical", value: .library) {
                NavigationStack { LibraryView(api: api) }
            }
            Tab(value: .search, role: .search) {
                NavigationStack { SearchView(api: api) }
            } label: {
                Label("搜索", systemImage: "magnifyingglass")
            }
        }
        .onChange(of: tab) { _, destination in
            if destination == .discover { hasOpenedDiscover = true }
        }
        .sensoryFeedback(.selection, trigger: player.wantsPlayback)
        .sensoryFeedback(.selection, trigger: player.chapterFeedback)
        .sensoryFeedback(.selection, trigger: player.rate)
        .sensoryFeedback(.selection, trigger: player.sleepChoice)
        .tabBarMinimizeBehavior(.onScrollDown)
        .tabViewBottomAccessory(isEnabled: player.selection != nil) {
            MiniPlayer { showsPlayer = true }
        }
        .sheet(isPresented: $showsPlayer) {
            FullPlayerView()
                .presentationDetents([.large])
                .presentationDragIndicator(.visible)
        }
        .alert("播放遇到问题", isPresented: Binding(
            get: { !showsPlayer && player.issue != nil },
            set: { if !$0 { player.clearIssue() } }
        )) {
            Button("重试") { player.retryPlayback() }
            Button("好", role: .cancel) { player.clearIssue() }
        } message: {
            Text(player.issue ?? "")
        }
    }
}
