import UIKit

enum KeyAction {
    case digit(String), insert(String), delete, space, enter, globe
    case chinese, english, symbols, shift, pinyin
}

struct KeySpec {
    let title: String
    let subtitle: String?
    let action: KeyAction
    let symbol: String?
    let width: CGFloat
    let style: KeyStyle

    init(_ title: String, _ action: KeyAction, subtitle: String? = nil, symbol: String? = nil,
         width: CGFloat = 1, style: KeyStyle = .character) {
        self.title = title
        self.subtitle = subtitle
        self.action = action
        self.symbol = symbol
        self.width = width
        self.style = style
    }
}

enum KeyStyle { case character, utility, action }

final class KeyboardUI: UIView, UIScrollViewDelegate {
    var onKey: ((KeyAction) -> Void)?
    var onCandidate: ((String, UInt64) -> Void)?
    var onPinyin: ((String?) -> Void)?
    var onGlobe: ((UIButton) -> Void)?

    private let strip = UIScrollView()
    private let candidates = UIStackView()
    private let rows = UIStackView()
    private let footer = UIView()
    private let reading = UIButton(type: .system)
    private weak var pinyinButton: UIButton?
    private let mark = UIImageView(image: UIImage(systemName: "sparkle"))
    private let separator = UIView()
    private var frozen = false
    private var lastVersion: UInt64?
    var acceptsReordering: Bool { !frozen && !strip.isTracking && !strip.isDecelerating }

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .systemGray5
        directionalLayoutMargins = .init(top: 23, leading: 7, bottom: 4, trailing: 7)

        rows.axis = .vertical
        rows.distribution = .fillEqually
        rows.spacing = 5

        strip.showsHorizontalScrollIndicator = false
        strip.alwaysBounceHorizontal = false
        strip.delaysContentTouches = false
        strip.delegate = self

        candidates.axis = .horizontal
        candidates.alignment = .fill
        candidates.spacing = 3
        candidates.translatesAutoresizingMaskIntoConstraints = false
        strip.addSubview(candidates)
        NSLayoutConstraint.activate([
            candidates.leadingAnchor.constraint(equalTo: strip.contentLayoutGuide.leadingAnchor),
            candidates.trailingAnchor.constraint(equalTo: strip.contentLayoutGuide.trailingAnchor),
            candidates.topAnchor.constraint(equalTo: strip.contentLayoutGuide.topAnchor),
            candidates.bottomAnchor.constraint(equalTo: strip.contentLayoutGuide.bottomAnchor),
            candidates.heightAnchor.constraint(equalTo: strip.frameLayoutGuide.heightAnchor)
        ])

        reading.tintColor = .label
        reading.backgroundColor = .tertiarySystemBackground
        reading.layer.cornerRadius = 7
        reading.showsMenuAsPrimaryAction = true
        reading.titleLabel?.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
        reading.titleLabel?.adjustsFontSizeToFitWidth = true
        reading.titleLabel?.minimumScaleFactor = 0.65

        mark.tintColor = .systemIndigo
        mark.contentMode = .center
        mark.accessibilityLabel = "已按语境排序"
        mark.setContentCompressionResistancePriority(.required, for: .horizontal)

        let bar = UIStackView(arrangedSubviews: [reading, strip, mark])
        bar.spacing = 6
        bar.alignment = .center
        strip.setContentHuggingPriority(.defaultLow, for: .horizontal)
        separator.backgroundColor = .separator

        let content = UIStackView(arrangedSubviews: [bar, separator, rows, footer])
        content.axis = .vertical
        content.spacing = 4
        content.translatesAutoresizingMaskIntoConstraints = false
        addSubview(content)

        let margins = layoutMarginsGuide
        NSLayoutConstraint.activate([
            content.leadingAnchor.constraint(equalTo: margins.leadingAnchor),
            content.trailingAnchor.constraint(equalTo: margins.trailingAnchor),
            content.topAnchor.constraint(equalTo: margins.topAnchor),
            content.bottomAnchor.constraint(equalTo: margins.bottomAnchor),
            bar.heightAnchor.constraint(equalToConstant: 44),
            footer.heightAnchor.constraint(equalToConstant: 46),
            strip.heightAnchor.constraint(equalTo: bar.heightAnchor),
            reading.widthAnchor.constraint(equalToConstant: 55),
            reading.heightAnchor.constraint(equalToConstant: 40),
            mark.widthAnchor.constraint(equalToConstant: 22),
            separator.heightAnchor.constraint(equalToConstant: 1)
        ])
        reading.isHidden = true
        mark.isHidden = true
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError() }

    func render(_ values: [Candidate], pinyin: [String], chosenPinyin: String?, digits: String, version: UInt64, ranked: Bool) {
        if lastVersion != version {
            frozen = false
            strip.setContentOffset(.zero, animated: false)
        }
        lastVersion = version
        mark.isHidden = !ranked
        mark.isAccessibilityElement = ranked
        reading.isHidden = true
        reading.setTitle(chosenPinyin ?? digits, for: .normal)
        reading.accessibilityLabel = "当前拼音或按键 \(chosenPinyin ?? digits)"
        reading.accessibilityHint = "打开拼音筛选"
        var pinyinActions: [UIMenuElement] = [
            UIAction(title: "全部拼音", state: chosenPinyin == nil ? .on : .off) { [weak self] _ in
                self?.onPinyin?(nil)
            }
        ]
        pinyinActions += pinyin.map { value in
            UIAction(title: value, state: chosenPinyin == value ? .on : .off) { [weak self] _ in
                self?.onPinyin?(value)
            }
        }
        reading.menu = UIMenu(title: "选择拼音", children: pinyinActions)
        pinyinButton?.menu = reading.menu

        candidates.arrangedSubviews.forEach { $0.removeFromSuperview() }
        if values.isEmpty {
            let hint = UILabel()
            hint.text = digits.isEmpty ? " " : "无候选"
            hint.textColor = .secondaryLabel
            hint.font = .preferredFont(forTextStyle: .footnote)
            hint.isAccessibilityElement = !digits.isEmpty
            candidates.addArrangedSubview(hint)
        }
        for (index, value) in values.enumerated() {
            let button = CandidateButton()
            let size = min(24, UIFontMetrics(forTextStyle: .title3).scaledValue(for: 19))
            var configuration = UIButton.Configuration.plain()
            configuration.contentInsets = .init(top: 0, leading: 9, bottom: 0, trailing: 9)
            configuration.baseForegroundColor = index == 0 ? .systemIndigo : .label
            var title = AttributedString(value.text)
            title.font = .systemFont(ofSize: size, weight: index == 0 ? .semibold : .regular)
            configuration.attributedTitle = title
            button.configuration = configuration
            button.accessibilityLabel = value.text
            button.accessibilityHint = value.pinyin
            button.onFocus = { [weak self] in self?.frozen = true }
            button.widthAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
            button.addAction(UIAction { [weak self] _ in self?.frozen = true }, for: .touchDown)
            button.addAction(UIAction { [weak self] _ in self?.onCandidate?(value.text, version) }, for: .primaryActionTriggered)
            candidates.addArrangedSubview(button)
        }
    }

    func renderKeys(_ layout: [[KeySpec]]) {
        rows.arrangedSubviews.forEach { $0.removeFromSuperview() }
        footer.subviews.forEach { $0.removeFromSuperview() }
        pinyinButton = nil
        if layout.count == 4, layout[3].first?.title == "选拼音" {
            renderChineseGrid(layout)
            return
        }
        footer.isHidden = true
        for specs in layout {
            let row = UIStackView()
            row.distribution = .fill
            row.spacing = 5
            rows.addArrangedSubview(row)
            var first: (UIButton, CGFloat)?
            for spec in specs {
                let button = KeyButton(spec: spec)
                row.addArrangedSubview(button)
                if let (reference, width) = first {
                    button.widthAnchor.constraint(equalTo: reference.widthAnchor, multiplier: spec.width / width).isActive = true
                } else {
                    first = (button, spec.width)
                }
                switch spec.action {
                case .globe: onGlobe?(button)
                default: button.addAction(UIAction { [weak self] _ in self?.onKey?(spec.action) }, for: .primaryActionTriggered)
                }
            }
        }
    }

    private func renderChineseGrid(_ layout: [[KeySpec]]) {
        footer.isHidden = false
        let grid = UIStackView()
        grid.axis = .vertical
        grid.distribution = .fillEqually
        grid.spacing = 6
        rows.addArrangedSubview(grid)

        var cells: [[UIView]] = []
        for rowNumber in 0..<4 {
            let row = UIStackView()
            row.spacing = 6
            row.distribution = .fill
            grid.addArrangedSubview(row)
            var current: [UIView] = []
            for column in 0..<5 {
                let cell: UIView
                if rowNumber == 3 && column == 3 { continue }
                if rowNumber >= 2 && (column == 0 || column == 4) {
                    cell = UIView()
                } else if rowNumber == 3 && column == 2 {
                    cell = makeKey(layout[3][1])
                } else {
                    let index = rowNumber == 3 ? 0 : column
                    cell = makeKey(layout[rowNumber][index])
                }
                row.addArrangedSubview(cell)
                current.append(cell)
                if rowNumber == 3 && column == 2 {
                    cell.widthAnchor.constraint(equalTo: cells[0][0].widthAnchor, multiplier: 2, constant: 6).isActive = true
                } else if let reference = cells.first?.first ?? current.first, cell !== reference {
                    cell.widthAnchor.constraint(equalTo: reference.widthAnchor).isActive = true
                }
            }
            cells.append(current)
        }

        for (spec, column) in [(layout[2][0], 0), (layout[2][4], 4)] {
            let button = makeKey(spec)
            button.translatesAutoresizingMaskIntoConstraints = false
            grid.addSubview(button)
            NSLayoutConstraint.activate([
                button.leadingAnchor.constraint(equalTo: cells[2][column].leadingAnchor),
                button.trailingAnchor.constraint(equalTo: cells[2][column].trailingAnchor),
                button.topAnchor.constraint(equalTo: cells[2][column].topAnchor),
                button.bottomAnchor.constraint(equalTo: cells[3][column == 0 ? 0 : 3].bottomAnchor)
            ])
        }

        let globe = UIButton(type: .system)
        globe.setImage(UIImage(systemName: "globe", withConfiguration: UIImage.SymbolConfiguration(pointSize: 23)), for: .normal)
        globe.tintColor = .label
        globe.accessibilityLabel = "切换键盘"
        onGlobe?(globe)
        globe.translatesAutoresizingMaskIntoConstraints = false
        footer.addSubview(globe)
        NSLayoutConstraint.activate([
            globe.leadingAnchor.constraint(equalTo: footer.leadingAnchor),
            globe.topAnchor.constraint(equalTo: footer.topAnchor),
            globe.bottomAnchor.constraint(equalTo: footer.bottomAnchor),
            globe.widthAnchor.constraint(equalTo: cells[0][0].widthAnchor)
        ])
    }

    private func makeKey(_ spec: KeySpec) -> KeyButton {
        let button = KeyButton(spec: spec)
        switch spec.action {
        case .globe: onGlobe?(button)
        case .pinyin:
            button.showsMenuAsPrimaryAction = true
            button.menu = reading.menu
            pinyinButton = button
        default:
            button.addAction(UIAction { [weak self] _ in self?.onKey?(spec.action) }, for: .primaryActionTriggered)
        }
        return button
    }

    func scrollViewWillBeginDragging(_ scrollView: UIScrollView) {
        frozen = true
    }
}

private final class KeyButton: UIButton {
    private let spec: KeySpec

    init(spec: KeySpec) {
        self.spec = spec
        super.init(frame: .zero)
        var configuration = UIButton.Configuration.filled()
        configuration.cornerStyle = .fixed
        configuration.contentInsets = .init(top: 0, leading: 0, bottom: 0, trailing: 0)
        configuration.background.cornerRadius = 7
        configuration.titleAlignment = .center
        configuration.image = spec.symbol.flatMap { UIImage(systemName: $0) }
        configuration.preferredSymbolConfigurationForImage = UIImage.SymbolConfiguration(pointSize: 17, weight: .medium)
        let pointSize = spec.subtitle == nil && spec.title.count > 1 ? 15.0 : 20.0
        if spec.symbol == nil {
            var title = AttributedString(spec.title)
            title.font = .systemFont(ofSize: pointSize, weight: .medium)
            configuration.attributedTitle = title
        }
        if let subtitle = spec.subtitle {
            var caption = AttributedString(subtitle)
            caption.font = .systemFont(ofSize: 10, weight: .semibold)
            configuration.attributedSubtitle = caption
            configuration.titlePadding = 0
        }
        self.configuration = configuration
        accessibilityLabel = [spec.title, spec.subtitle].compactMap { $0 }.joined(separator: " ")
        accessibilityIdentifier = "gray-key-" + spec.title
        configurationUpdateHandler = { [weak self] _ in self?.updateAppearance() }
        updateAppearance()
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError() }

    private func updateAppearance() {
        guard var configuration else { return }
        let fill: UIColor
        let ink: UIColor
        switch spec.style {
        case .character: fill = .secondarySystemGroupedBackground; ink = .label
        case .utility: fill = .systemGray4; ink = .label
        case .action: fill = .systemIndigo; ink = .white
        }
        configuration.baseBackgroundColor = isHighlighted ? fill.withAlphaComponent(0.58) : fill
        configuration.baseForegroundColor = ink
        self.configuration = configuration
    }
}

private final class CandidateButton: UIButton {
    var onFocus: (() -> Void)?

    override func accessibilityElementDidBecomeFocused() {
        super.accessibilityElementDidBecomeFocused()
        onFocus?()
    }
}
