import SwiftUI
import UIKit

struct ContentView: View {
    private let storage = SharedStorage()
    @State private var config = RankingConfiguration()
    @State private var key = ""
    @State private var applied = RankingConfiguration()
    @State private var savedKey = ""
    @State private var sandbox = ""
    @State private var status: String?
    @State private var isError = false
    @State private var didLoad = false
    @State private var confirmReset = false
    @State private var testing: Task<Void, Never>?
    @FocusState private var editing: Bool

    var body: some View {
        NavigationStack {
            Form {
                Section("启用键盘") {
                    Text("打开系统设置 → 通用 → 键盘 → 键盘 → 添加新键盘，选择 Gray-IME。输入时长按地球仪切换。")
                    Text("离线九键可直接使用。启用在线排序时，还需在系统键盘设置中打开「允许完全访问」。")
                        .foregroundStyle(.secondary)
                    TextField("试打九键", text: $sandbox, axis: .vertical)
                        .lineLimit(2...4)
                        .focused($editing)
                        .accessibilityHint("切换到 Gray-IME 后可测试拼音和候选")
                }

                Section {
                    Toggle("AI 候选排序", isOn: Binding(
                        get: { config.aiEnabled },
                        set: { enabled in
                            config.aiEnabled = enabled
                            if !enabled && applied.aiEnabled { stopAI() }
                        }
                    ))
                    Toggle("允许发送光标前后文字", isOn: Binding(
                        get: { config.allowContext },
                        set: { allowed in
                            config.allowContext = allowed
                            if !allowed && applied.allowContext { stopSendingContext() }
                        }
                    ))
                    Toggle("显示 AI 排序标记", isOn: $config.showAIMark)
                    if applied.aiEnabled {
                        Button("立即关闭 AI", role: .destructive, action: stopAI)
                    }
                } header: {
                    Text("候选与隐私")
                } footer: {
                    Text("在线排序会将按键、拼音和候选发送给你配置的服务。开启上下文才会附带光标前后的有限文字。候选需要手动选取。")
                }

                Section {
                    TextField("Base URL", text: $config.baseURL, prompt: Text("https://api.example.com/v1"))
                        .keyboardType(.URL)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                        .focused($editing)
                    SecureField("API Key（可选）", text: $key)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                        .focused($editing)
                    TextField("Model", text: $config.model)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                        .focused($editing)
                    NavigationLink("模型与请求参数") { requestSettings }
                    Button(action: testService) {
                        if testing == nil {
                            Text("测试 API")
                        } else {
                            HStack {
                                ProgressView()
                                Text("正在测试")
                            }
                        }
                    }
                    .disabled(testing != nil)
                    if let status {
                        Label(status, systemImage: isError ? "exclamationmark.circle" : "info.circle")
                            .font(.footnote)
                            .foregroundStyle(isError ? Color.red : Color.secondary)
                            .accessibilityIdentifier("gray-settings-result")
                    }
                } header: {
                    Text("模型服务")
                } footer: {
                    Text("API Key 存在共享钥匙串。测试发送固定示例，可能产生服务费用。")
                }

                Section {
                    NavigationLink("数据发送范围") { privacy }
                    Button("清除本地配置", role: .destructive) { confirmReset = true }
                }
            }
            .navigationTitle("Gray-IME")
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("保存", action: save)
                        .disabled(!didLoad || (config == applied && key == savedKey))
                }
            }
            .task { load() }
            .confirmationDialog("清除设置和 API Key？", isPresented: $confirmReset, titleVisibility: .visible) {
                Button("清除本地配置", role: .destructive, action: reset)
            }
        }
    }

    private var requestSettings: some View {
        Form {
            Section("模型") {
                TextField("Temperature", value: $config.temperature, format: .number)
                    .keyboardType(.decimalPad)
                    .accessibilityLabel("Temperature")
                Stepper("Max Tokens  \(config.maxTokens)", value: $config.maxTokens, in: 64...8192, step: 64)
                Stepper("请求超时  \(config.timeout.formatted()) 秒", value: $config.timeout, in: 0.5...20, step: 0.5)
                Text("System Prompt")
                    .font(.subheadline)
                TextEditor(text: $config.systemPrompt)
                    .frame(minHeight: 155)
                    .accessibilityLabel("System Prompt")
                Button("恢复默认提示词") { config.systemPrompt = RankingConfiguration.defaultPrompt }
            }
            Section("候选请求") {
                Stepper("防抖  \(config.debounceMilliseconds) ms", value: $config.debounceMilliseconds, in: 50...2000, step: 10)
                Stepper("最短请求间隔  \(config.minimumIntervalMilliseconds) ms", value: $config.minimumIntervalMilliseconds, in: 150...5000, step: 50)
                Stepper("候选数  \(config.candidateCount)", value: $config.candidateCount, in: 2...50)
                Stepper("光标前  \(config.beforeLength) 字", value: $config.beforeLength, in: 0...240, step: 5)
                Stepper("光标后  \(config.afterLength) 字", value: $config.afterLength, in: 0...80, step: 5)
            }
        }
        .navigationTitle("模型与请求参数")
        .navigationBarTitleDisplayMode(.inline)
        .scrollDismissesKeyboard(.interactively)
    }

    private var privacy: some View {
        Form {
            Section("在线请求") {
                Text("默认关闭。启用后，服务会收到当前按键序列、可选拼音和用于排序的本地候选。允许发送上下文时，服务还会收到 iOS 提供的光标附近文字，默认最多前 80 字、后 20 字。")
                Text("关闭上下文时，光标前后字段为空。默认使用 HTTPS。局域网 HTTPS 服务可先在主应用测试并授予局域网访问权限。")
            }
            Section("本机数据") {
                Text("排序缓存仅保存在键盘进程内存中，离开键盘或关闭功能时清除。API Key 存在共享钥匙串。Gray-IME 不读取剪贴板，不保存输入历史，也没有广告和分析 SDK。")
            }
            Section("系统限制") {
                Text("密码框、部分电话键盘输入框和禁止第三方键盘的 App 由系统接管。网络不可用、模型超时或返回无效数据时，候选沿用本地顺序。")
            }
        }
        .navigationTitle("数据发送范围")
        .navigationBarTitleDisplayMode(.inline)
    }

    private func load() {
        guard !didLoad else { return }
        didLoad = true
        config = storage.load()
        applied = config
        do {
            key = try storage.readKey()
            savedKey = key
        } catch { report(error.localizedDescription, error: true) }
    }

    private func save() {
        let draft = config.validated
        guard !draft.aiEnabled || draft.canRank else {
            report("请输入有效的 HTTPS Base URL 和模型名称。", error: true)
            return
        }
        do {
            // Disable the existing profile before changing its credential.
            if applied.aiEnabled && key != savedKey {
                var disabled = applied
                disabled.aiEnabled = false
                try storage.save(disabled)
                applied = disabled
            }
            if key != savedKey {
                let trimmed = key.trimmingCharacters(in: .whitespacesAndNewlines)
                guard !trimmed.contains(where: { $0.isNewline }) else {
                    report("API Key 必须是单行。", error: true)
                    return
                }
                try storage.saveKey(trimmed)
                key = trimmed
                savedKey = key
            }
            try storage.save(draft)
            config = draft
            applied = draft
            editing = false
            report("设置已保存。")
        } catch { report(error.localizedDescription, error: true) }
    }

    private func stopAI() {
        testing?.cancel()
        testing = nil
        var disabled = applied
        disabled.aiEnabled = false
        do {
            try storage.save(disabled)
            applied = disabled
            config.aiEnabled = false
            report("AI 已关闭。")
        } catch {
            config.aiEnabled = applied.aiEnabled
            report(error.localizedDescription, error: true)
        }
    }

    private func stopSendingContext() {
        var privateProfile = applied
        privateProfile.allowContext = false
        do {
            try storage.save(privateProfile)
            applied = privateProfile
        } catch {
            config.allowContext = applied.allowContext
            report(error.localizedDescription, error: true)
        }
    }

    private func reset() {
        testing?.cancel()
        testing = nil
        do {
            try storage.reset()
            config = RankingConfiguration()
            applied = config
            key = ""
            savedKey = ""
            report("本地配置已清除。")
        } catch {
            applied = storage.load()
            config = applied
            report(error.localizedDescription, error: true)
        }
    }

    private func testService() {
        let draft = config
        let inputKey = key.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !inputKey.contains(where: { $0.isNewline }) else {
            report("API Key 必须是单行。", error: true)
            return
        }
        status = nil
        editing = false
        testing = Task { @MainActor in
            do {
                let candidates = try await LLMService().rank(.test, configuration: draft, key: inputKey)
                guard !Task.isCancelled else { return }
                report(candidates.first == "啊" ? "连接成功，测试句的首选为「啊」。" : "连接成功，返回了有效候选排序。")
            } catch {
                guard !Task.isCancelled else { return }
                let message = (error as? LLMService.Failure)?.localizedDescription ?? "无法连接服务，请检查网络与超时设置。"
                report(message, error: true)
            }
            testing = nil
        }
    }

    private func report(_ message: String, error: Bool = false) {
        status = message
        isError = error
    }
}
