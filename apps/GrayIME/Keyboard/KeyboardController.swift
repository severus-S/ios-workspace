import UIKit

final class KeyboardController: UIInputViewController {
    private let layout = KeyboardUI()
    private let storage = SharedStorage()
    private let manager = CandidateManager()
    private let ranker = CandidateRanker()
    private var engine: InputEngine?
    private var keyboardHeight: NSLayoutConstraint?
    private var active = false
    private var document: UUID?
    private var fieldGeneration: UInt64 = 0
    private var resultMarked = false
    private var renderedGlobe: Bool?
    private var renderedReturn: String?
    private var mode: KeyboardMode = .chinese
    private var shifted = false

    override func loadView() {
        let input = UIInputView(frame: .zero, inputViewStyle: .keyboard)
        input.allowsSelfSizing = true
        view = input
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        if let lexicon = Bundle.main.url(forResource: "T9", withExtension: "graylex") {
            engine = try? InputEngine(contentsOf: lexicon)
        }
        layout.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(layout)
        let height = view.heightAnchor.constraint(equalToConstant: 328)
        height.priority = .init(999)
        height.isActive = true
        keyboardHeight = height
        NSLayoutConstraint.activate([
            layout.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
            layout.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
            layout.topAnchor.constraint(equalTo: view.topAnchor),
            layout.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor)
        ])

        layout.onKey = { [weak self] in self?.handle($0) }
        layout.onCandidate = { [weak self] text, version in self?.choose(text, version: version) }
        layout.onPinyin = { [weak self] pinyin in
            guard let self, !self.manager.digits.isEmpty else { return }
            self.update(self.manager.digits, pinyin: pinyin)
        }
        layout.onGlobe = { [weak self] button in
            guard let self else { return }
            button.addTarget(self, action: #selector(UIInputViewController.handleInputModeList(from:with:)), for: .allTouchEvents)
        }
        view.accessibilityIdentifier = "gray-ime-keyboard"
        renderKeys()
        render()
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        active = true
        document = textDocumentProxy.documentIdentifier
        synchronizeTraits()
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        active = false
        fieldGeneration &+= 1
        ranker.cancel(clearCache: true)
        update("")
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        let width = view.bounds.width
        let orientation = view.window?.windowScene?.interfaceOrientation
        let landscape = orientation?.isLandscape == true || width >= 560
        let contentHeight: CGFloat = landscape ? 238 : (width >= 410 ? 338 : 328)
        let total = contentHeight + view.safeAreaInsets.bottom
        if keyboardHeight?.constant != total { keyboardHeight?.constant = total }
        layout.directionalLayoutMargins = .init(top: landscape ? 4 : 23, leading: 7, bottom: 4, trailing: 7)
        synchronizeTraits()
    }

    override func textDidChange(_ textInput: UITextInput?) {
        super.textDidChange(textInput)
        fieldChanged()
    }

    override func selectionDidChange(_ textInput: UITextInput?) {
        super.selectionDidChange(textInput)
        fieldChanged()
    }

    private func fieldChanged() {
        guard isViewLoaded, active else { return }
        fieldGeneration &+= 1
        synchronizeTraits()
        let id = textDocumentProxy.documentIdentifier
        if document != id {
            document = id
            ranker.cancel(clearCache: true)
        }
        update("")
    }

    private func synchronizeTraits() {
        if let appearance = textDocumentProxy.keyboardAppearance {
            let style: UIUserInterfaceStyle
            switch appearance {
            case .dark: style = .dark
            case .light: style = .light
            default: style = .unspecified
            }
            if overrideUserInterfaceStyle != style { overrideUserInterfaceStyle = style }
        }
        if renderedGlobe != needsInputModeSwitchKey || renderedReturn != returnLabel { renderKeys() }
    }

    private var returnLabel: String {
        switch textDocumentProxy.returnKeyType ?? .default {
        case .go: return "前往"
        case .search, .google, .yahoo: return "搜索"
        case .join: return "加入"
        case .route: return "路线"
        case .send: return "发送"
        case .done: return "完成"
        case .next: return "下一项"
        case .continue: return "继续"
        case .emergencyCall: return "紧急呼叫"
        default: return "换行"
        }
    }

    private func renderKeys() {
        let showGlobe = needsInputModeSwitchKey
        let label = returnLabel
        renderedGlobe = showGlobe
        renderedReturn = label
        layout.renderKeys(mode.keys(globe: showGlobe, shifted: shifted, returnLabel: label))
    }

    private func handle(_ action: KeyAction) {
        switch action {
        case .digit(let digit):
            guard manager.digits.count < InputEngine.maxKeys else { return }
            update(manager.digits + digit)
        case .insert(let text):
            update("")
            textDocumentProxy.insertText(text)
            if shifted { shifted = false; renderKeys() }
        case .delete:
            if manager.digits.isEmpty { textDocumentProxy.deleteBackward() }
            else { update(String(manager.digits.dropLast())) }
        case .space:
            if manager.digits.isEmpty { textDocumentProxy.insertText(" ") }
        case .enter:
            if manager.digits.isEmpty { textDocumentProxy.insertText("\n") }
        case .chinese: switchMode(.chinese)
        case .english: switchMode(.english)
        case .symbols: switchMode(.symbols)
        case .shift:
            shifted.toggle()
            renderKeys()
        case .pinyin: break
        case .globe: break
        }
    }

    private func switchMode(_ mode: KeyboardMode) {
        update("")
        self.mode = mode
        shifted = false
        renderKeys()
    }

    private func choose(_ text: String, version: UInt64) {
        guard active, document == textDocumentProxy.documentIdentifier,
              let selected = manager.choose(text, version: version) else { return }
        ranker.cancel()
        resultMarked = false
        render()
        textDocumentProxy.insertText(selected)
    }

    private func update(_ digits: String, pinyin: String? = nil) {
        ranker.cancel()
        let version = manager.update(digits, engine: engine, pinyin: pinyin)
        resultMarked = false
        render()
        guard !digits.isEmpty else { return }
        guard active, hasFullAccess, isEligibleField else {
            ranker.cancel(clearCache: true)
            return
        }
        let config = storage.load()
        guard config.canRank else {
            ranker.cancel(clearCache: true)
            return
        }
        let context = ContextProvider.capture(from: textDocumentProxy, settings: config)
        guard let request = manager.request(configuration: config, before: context.before, after: context.after) else { return }
        let documentID = textDocumentProxy.documentIdentifier
        let field = fieldGeneration
        ranker.schedule(request, settings: config, authorization: { [weak self] in
            guard let self, self.active, self.hasFullAccess, self.isEligibleField, self.manager.version == version,
                  self.fieldGeneration == field, self.textDocumentProxy.documentIdentifier == documentID,
                  self.storage.load() == config,
                  ContextProvider.capture(from: self.textDocumentProxy, settings: config) == context else { return nil }
            return try? self.storage.readKey()
        }, delivery: { [weak self] ranked in
            guard let self, self.layout.acceptsReordering,
                  self.manager.apply(ranked, from: request, version: version) else { return }
            self.resultMarked = config.showAIMark
            self.render()
        })
    }

    private var isEligibleField: Bool {
        let sensitive: [UITextContentType] = [.password, .newPassword, .oneTimeCode, .creditCardNumber]
        if let type = textDocumentProxy.textContentType ?? nil, sensitive.contains(type) { return false }
        return textDocumentProxy.isSecureTextEntry != true
    }

    private func render() {
        layout.render(manager.candidates, pinyin: manager.pinyin, chosenPinyin: manager.chosenPinyin,
                      digits: manager.digits, version: manager.version, ranked: resultMarked)
    }
}

enum ContextProvider {
    struct Snapshot: Equatable {
        let before: String
        let after: String
    }

    static func capture(from proxy: UITextDocumentProxy, settings: RankingConfiguration) -> Snapshot {
        guard settings.allowContext else { return Snapshot(before: "", after: "") }
        let before = settings.beforeLength == 0 ? "" : String((proxy.documentContextBeforeInput ?? "").suffix(settings.beforeLength))
        let after = settings.afterLength == 0 ? "" : String((proxy.documentContextAfterInput ?? "").prefix(settings.afterLength))
        return Snapshot(before: before, after: after)
    }
}
