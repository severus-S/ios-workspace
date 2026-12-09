import SwiftUI
import WebKit

struct XimalayaAccountView: View {
    let api: APIClient
    @State private var scanning = false
    @State private var loggingIn = false
    @State private var message = ""
    @State private var hasLogin = false

    var body: some View {
        Form {
            Section {
                Button("喜马拉雅 App 扫码登录") { scanning = true }
                Button(hasLogin ? "更新网页登录" : "登录喜马拉雅") { loggingIn = true }
                if hasLogin {
                    Button("清除本机登录状态", role: .destructive) {
                        Task {
                            do {
                                try await api.logout()
                                hasLogin = false
                                message = "已清除。"
                            } catch { message = error.localizedDescription }
                        }
                    }
                }
            } footer: {
                Text("可扫码或使用喜马拉雅网页登录。登录状态保存在本机钥匙串，不随资料库同步。网站会话过期后需要重新登录。")
            }
            if !message.isEmpty { Text(message) }
        }
        .navigationTitle("账号")
        .task { hasLogin = await api.hasSavedLogin }
        .sheet(isPresented: $scanning) {
            ScanSheet(api: api) {
                hasLogin = true
                message = "扫码登录已验证并保存。"
                scanning = false
            }
        }
        .sheet(isPresented: $loggingIn) {
            LoginSheet(api: api) {
                hasLogin = true
                message = "登录状态已验证并保存。"
                loggingIn = false
            }
        }
    }
}

private struct ScanSheet: View {
    let api: APIClient
    let saved: () -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var image: UIImage?
    @State private var issue: String?
    @State private var attempt = UUID()

    var body: some View {
        NavigationStack {
            VStack(spacing: 20) {
                if let image {
                    Image(uiImage: image).interpolation(.none).resizable().scaledToFit().frame(maxWidth: 250)
                    Text("用喜马拉雅 App 扫码，并在该 App 中确认登录。")
                } else if issue == nil { ProgressView("正在获取二维码") }
                if let issue {
                    Text(issue)
                    Button("重新获取二维码") { attempt = UUID() }
                }
            }
            .padding()
            .navigationTitle("扫码登录")
            .toolbar { Button("关闭") { dismiss() } }
            .task(id: attempt) {
                image = nil
                issue = nil
                do {
                    try await api.scanLogin { bytes in
                        await MainActor.run { image = UIImage(data: bytes) }
                    }
                    if !Task.isCancelled { saved() }
                } catch {
                    if !Task.isCancelled { issue = error.localizedDescription; image = nil }
                }
            }
        }
    }
}

private struct LoginSheet: View {
    let api: APIClient
    let saved: () -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var store = WKWebsiteDataStore.nonPersistent()
    @State private var saving = false
    @State private var issue: String?

    var body: some View {
        NavigationStack {
            LoginPage(store: store)
                .navigationTitle("喜马拉雅网页登录")
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .cancellationAction) {
                        Button("取消") { dismiss() }.disabled(saving)
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        Button("完成登录") {
                            saving = true
                            Task {
                                defer { saving = false }
                                do {
                                    let cookies = await store.httpCookieStore.allCookies()
                                    try await api.useLogin(cookies)
                                    saved()
                                } catch { issue = error.localizedDescription }
                            }
                        }.disabled(saving)
                    }
                }
                .alert("未保存登录状态", isPresented: Binding(get: { issue != nil }, set: { if !$0 { issue = nil } })) {
                    Button("好") { issue = nil }
                } message: { Text(issue ?? "") }
        }
        .interactiveDismissDisabled(saving)
    }
}

private struct LoginPage: UIViewRepresentable {
    let store: WKWebsiteDataStore

    func makeCoordinator() -> Coordinator { Coordinator() }
    func makeUIView(context: Context) -> WKWebView {
        let config = WKWebViewConfiguration()
        config.websiteDataStore = store
        let view = WKWebView(frame: .zero, configuration: config)
        view.navigationDelegate = context.coordinator
        view.load(URLRequest(url: URL(string: "https://passport.ximalaya.com/page/web/login")!))
        return view
    }

    func updateUIView(_ view: WKWebView, context: Context) {}

    final class Coordinator: NSObject, WKNavigationDelegate {
        func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                     decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
            if action.targetFrame?.isMainFrame == false { decisionHandler(.allow); return }
            guard let url = action.request.url, url.scheme == "https", let host = url.host?.lowercased(),
                  host == "ximalaya.com" || host.hasSuffix(".ximalaya.com") else {
                decisionHandler(.cancel)
                return
            }
            decisionHandler(.allow)
        }
    }
}
