#include "cloudsettings.h"
#include "cloudconnection.h"
#include "cloudprofile.h"
#include "settingcontrols.h"
#include "uipalette.h"
#include <QtWidgets>
#include <functional>

namespace {
class MaintenanceFlow : public QLayout {
public:
    explicit MaintenanceFlow(QWidget *parent = nullptr) : QLayout(parent) { setContentsMargins(0, 0, 0, 0); setSpacing(10); }
    ~MaintenanceFlow() override { while (auto item = takeAt(0)) delete item; }
    void addItem(QLayoutItem *item) override { items.append(item); }
    int count() const override { return items.size(); }
    QLayoutItem *itemAt(int index) const override { return items.value(index); }
    QLayoutItem *takeAt(int index) override { return index >= 0 && index < items.size() ? items.takeAt(index) : nullptr; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override {
        QSize size;
        for (auto item : items) size = size.expandedTo(item->minimumSize());
        return size;
    }
    void setGeometry(const QRect &rect) override { QLayout::setGeometry(rect); arrange(rect, true); }
private:
    int arrange(const QRect &rect, bool apply) const {
        int x = rect.x(), y = rect.y(), lineHeight = 0;
        for (auto item : items) {
            const auto size = item->sizeHint();
            if (x > rect.x() && x + size.width() > rect.x() + rect.width()) {
                x = rect.x(); y += lineHeight + spacing(); lineHeight = 0;
            }
            if (apply) item->setGeometry(QRect(QPoint(x, y), size));
            x += size.width() + spacing();
            lineHeight = qMax(lineHeight, size.height());
        }
        return y + lineHeight - rect.y();
    }
    QList<QLayoutItem *> items;
};
struct CredentialField {
    QString key;
    QString caption;
    QLineEdit *input;
    QLabel *status;
    QCheckBox *clear;

    void apply(const QJsonObject &config) const {
        const auto metadata = config["credentialStatus"].toObject()[key].toObject();
        const auto source = metadata["source"].toString();
        const auto masked = config[key].toString();
        QString state = masked.isEmpty() ? "未配置" : "已配置（" + (key == "apiKey" ? QString("••••••••") : masked) + "）";
        if (source == "cleared") state = "已清除";
        if (source == "environment") state += " · 部署环境提供";
        else if (source == "stored") state += " · 服务器保存";
        const auto updated = metadata["updatedAt"].toInteger();
        state += updated > 0 ? " · 最近修改 " + QDateTime::fromSecsSinceEpoch(updated).toString("yyyy-MM-dd HH:mm:ss")
                             : " · 修改时间未知";
        status->setText(state);
        input->setPlaceholderText(masked.isEmpty() ? "输入新凭据" : "留空保留当前凭据");
    }

    void appendTo(QJsonObject &body) const {
        if (clear->isChecked()) body[key] = "";
        else if (!input->text().trimmed().isEmpty()) body[key] = input->text().trimmed();
    }
};

CredentialField credentialField(QFormLayout *form, const QString &key, const QString &caption, const QString &name) {
    auto container = new QWidget;
    auto layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    auto input = new QLineEdit;
    input->setObjectName(name);
    input->setEchoMode(QLineEdit::Password);
    input->setPlaceholderText("读取云端配置后可编辑，留空保留");
    auto status = new QLabel("尚未读取云端状态");
    status->setObjectName(name + "Status");
    status->setProperty("role", "muted");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    auto clear = new QCheckBox("清除此凭据");
    clear->setObjectName(name + "Clear");
    QObject::connect(clear, &QCheckBox::toggled, input, [input](bool checked) { input->setEnabled(!checked); });
    layout->addWidget(input);
    layout->addWidget(status);
    layout->addWidget(clear);
    form->addRow(SettingControls::label(caption), container);
    return {key, caption, input, status, clear};
}

std::function<void()> bindConfig(CloudSettings *owner, QFormLayout *form, QPushButton *load, QPushButton *save,
                const QString &path, const QList<CredentialField> &credentials, const QList<QWidget *> &fields,
                std::function<void(const QJsonObject &, const std::function<bool(QWidget *)> &)> apply, std::function<QJsonObject()> draft) {
    struct State {
        bool loaded = false;
        bool busy = false;
        quint64 operation = 0;
        QHash<QWidget *, quint64> edits;
        QString server;
    };
    auto serverIdentity = [] {
        QSettings settings;
        return settings.value("cloud/host").toString().trimmed().toLower() + ":" + settings.value("cloud/port", 443).toString();
    };
    auto state = QSharedPointer<State>::create();
    state->server = serverIdentity();
    for (auto field : fields) {
        if (auto input = qobject_cast<QLineEdit *>(field))
            QObject::connect(input, &QLineEdit::textEdited, owner, [=] { ++state->edits[field]; });
        else if (auto time = qobject_cast<QTimeEdit *>(field))
            QObject::connect(time, &QTimeEdit::timeChanged, owner, [=] { ++state->edits[field]; });
        else if (auto check = qobject_cast<QCheckBox *>(field))
            QObject::connect(check, &QCheckBox::clicked, owner, [=] { ++state->edits[field]; });
    }
    for (const auto &field : credentials) {
        QObject::connect(field.input, &QLineEdit::textEdited, owner, [=] { ++state->edits[field.input]; });
        QObject::connect(field.clear, &QCheckBox::clicked, owner, [=] { ++state->edits[field.clear]; });
    }
    auto feedback = new QLabel("尚未读取云端配置");
    feedback->setObjectName(save->objectName() + "Status");
    feedback->setTextFormat(Qt::PlainText);
    feedback->setWordWrap(true);
    form->addRow(feedback);
    save->setEnabled(false);
    QPointer<CloudSettings> guard(owner);
    auto request = [=](bool saving) {
        if (!CloudConnection::enabled()) { feedback->setText("请先启用个人云端"); return; }
        if (state->busy || (saving && !state->loaded)) return;
        auto body = saving ? draft() : QJsonObject();
        QStringList clearing;
        if (saving) {
            for (const auto &field : credentials) {
                field.appendTo(body);
                if (field.clear->isChecked()) clearing.append(field.caption);
            }
            if (!clearing.isEmpty() && QMessageBox::question(owner, "确认清除凭据",
                    "将清除 " + clearing.join("、") + "。部署环境中的对应值也将停止回填。继续？",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        }
        const auto submittedEdits = state->edits;
        const auto operation = ++state->operation;
        state->busy = true;
        load->setEnabled(false);
        save->setEnabled(false);
        feedback->setText(saving ? "正在保存…" : "正在读取…");
        CloudConnection::instance()->requestMethod(saving ? "PUT" : "GET", path, body,
            [=](const QJsonObject &result, const QString &error) {
                if (!guard || operation != state->operation) return;
                state->busy = false;
                load->setEnabled(true);
                if (error.isEmpty()) {
                    const auto writable = [=](QWidget *field) {
                        return saving ? state->edits.value(field) == submittedEdits.value(field)
                                      : state->edits.value(field) == 0;
                    };
                    apply(result, writable);
                    if (saving) {
                        for (auto field : fields)
                            if (state->edits.value(field) == submittedEdits.value(field)) state->edits.remove(field);
                    }
                    for (qsizetype i = 0; i < credentials.size(); ++i) {
                        const auto &field = credentials[i];
                        field.apply(result);
                        if (saving && state->edits.value(field.input) == submittedEdits.value(field.input) &&
                            state->edits.value(field.clear) == submittedEdits.value(field.clear)) {
                            field.input->clear();
                            field.clear->setChecked(false);
                            state->edits.remove(field.input);
                            state->edits.remove(field.clear);
                        }
                    }
                    state->loaded = true;
                }
                save->setEnabled(state->loaded);
                feedback->setText(error.isEmpty() ? (saving ? "已保存到云端" : "已读取云端配置") : "读取或保存失败，可重试：" + error);
            });
    };
    QObject::connect(load, &QPushButton::clicked, owner, [=] { request(false); });
    QObject::connect(save, &QPushButton::clicked, owner, [=] { request(true); });
    QObject::connect(CloudConnection::instance(), &CloudConnection::settingsChanged, owner, [=] {
        ++state->operation;
        state->busy = false;
        load->setEnabled(true);
        const auto server = serverIdentity();
        if (server != state->server) {
            state->server = server;
            state->loaded = false;
            state->edits.clear();
            for (auto field : fields) {
                if (auto input = qobject_cast<QLineEdit *>(field)) input->clear();
                else if (auto check = qobject_cast<QCheckBox *>(field)) check->setChecked(false);
            }
            for (const auto &field : credentials) {
                field.input->clear();
                field.clear->setChecked(false);
                field.status->setText("尚未读取当前服务器状态");
                field.input->setPlaceholderText("读取云端配置后可编辑，留空保留");
            }
        }
        save->setEnabled(state->loaded);
        feedback->setText("连接配置已改变，等待读取云端配置");
    });
    return [=] { request(false); };
}
}

CloudSettings::CloudSettings(QWidget *parent) : QWidget(parent) {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(20);
    auto segments = new QFrame;
    segments->setObjectName("cloudSegments");
    segments->setStyleSheet("QFrame#cloudSegments { background:#13161b; border-radius:9px; }"
                            "QPushButton { border:0; border-radius:6px; padding:7px 11px; color:#9ba3b0; background:transparent; }"
                            "QPushButton:checked { background:rgba(148,136,220,36); color:#9488dc; }");
    auto segmentLayout = new QHBoxLayout(segments);
    segmentLayout->setContentsMargins(3, 3, 3, 3);
    segmentLayout->setSpacing(2);
    auto buttons = new QButtonGroup(this);
    const QStringList titles{"连接与设备", "云端集成", "数据维护"};
    for (int i = 0; i < titles.size(); ++i) {
        auto button = new QPushButton(titles[i]);
        button->setCheckable(true);
        buttons->addButton(button, i);
        segmentLayout->addWidget(button);
    }
    segmentLayout->addStretch();
    layout->addWidget(segments);
    auto pages = new QStackedWidget;
    layout->addWidget(pages);
    QList<QVBoxLayout *> pageLayouts;
    for (int i = 0; i < titles.size(); ++i) {
        auto page = new QWidget;
        auto pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(20);
        pages->addWidget(page);
        pageLayouts.append(pageLayout);
    }
    connect(buttons, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    buttons->button(0)->setChecked(true);
    auto section = [=](int page, const QString &name, const QString &title, const QString &description) {
        auto group = new QGroupBox(title);
        group->setObjectName("cloudSection" + name);
        auto form = SettingControls::form(group);
        auto note = new QLabel(description);
        note->setProperty("role", "muted");
        note->setWordWrap(true);
        form->addRow(note);
        pageLayouts[page]->addWidget(group);
        return form;
    };
    auto connectionForm = section(0, "Connection", "连接与设备", "连接修改测试通过后应用。配对与设备管理使用当前连接。");
    auto mpForm = section(1, "MiniProgram", "小程序接入", "管理微信登录所需的应用身份。配置从当前服务器读取。");
    auto aiForm = section(1, "AI", "AI 与简报", "管理 DeepSeek 凭据、简报时间与联网权限。");
    auto wecomForm = section(1, "Wecom", "企微通知", "管理消息推送与接收。发送测试推送使用服务器已保存的设置。");
    auto siteForm = section(1, "Site", "个人主页", "管理公开展示的网站名称与备案信息。");
    auto maintenanceForm = section(2, "Maintenance", "数据维护", "同步冲突、备份恢复与旧数据迁移。");
    QTimer::singleShot(0, this, [=] {
        auto search = window()->findChild<QLineEdit *>("settingsSearch");
        if (!search) return;
        connect(search, &QLineEdit::textChanged, this, [=](const QString &text) {
            const auto query = text.trimmed();
            if (query.isEmpty()) return;
            auto ancestor = parentWidget();
            while (ancestor && !qobject_cast<QScrollArea *>(ancestor)) ancestor = ancestor->parentWidget();
            auto scroll = qobject_cast<QScrollArea *>(ancestor);
            for (int i = 0; i < pages->count(); ++i) {
                const auto labels = pages->widget(i)->findChildren<QLabel *>();
                for (auto label : labels) {
                    if (label->text().contains(query, Qt::CaseInsensitive)) {
                        buttons->button(i)->setChecked(true);
                        pages->setCurrentIndex(i);
                        auto anchor = label->parentWidget();
                        while (anchor && !qobject_cast<QGroupBox *>(anchor)) anchor = anchor->parentWidget();
                        if (scroll && anchor) scroll->ensureWidgetVisible(anchor);
                        return;
                    }
                }
                const auto groups = pages->widget(i)->findChildren<QGroupBox *>();
                for (auto group : groups) {
                    if (group->title().contains(query, Qt::CaseInsensitive)) {
                        buttons->button(i)->setChecked(true);
                        pages->setCurrentIndex(i);
                        if (scroll) scroll->ensureWidgetVisible(group);
                        return;
                    }
                }
            }
        });
    });
    auto form = connectionForm;
    QSettings settings;
    auto setup = new SettingButton("客户端配置向导");
    setup->setObjectName("openSetupWizard");
    connect(setup, &QPushButton::clicked, CloudConnection::instance(), &CloudConnection::setupRequested);
    auto enabled = new QCheckBox("启用个人云端");
    enabled->setObjectName("cloudEnabled");
    enabled->setChecked(CloudConnection::enabled());
    form->addRow(enabled);
    auto host = new QLineEdit(settings.value("cloud/host").toString());
    host->setObjectName("cloudHost");
    host->setPlaceholderText("服务器 IP 或域名");
    auto port = new NoWheelSpinBox;
    port->setRange(1, 65535);
    port->setValue(settings.value("cloud/port", 443).toInt());
    port->setMaximumWidth(110);
    auto addressRow = new QHBoxLayout;
    addressRow->setSpacing(10);
    addressRow->addWidget(host, 1);
    addressRow->addWidget(SettingControls::label("HTTPS 端口"));
    addressRow->addWidget(port);
    form->addRow(SettingControls::label("云端地址"), addressRow);
    auto token = new QLineEdit;
    token->setEchoMode(QLineEdit::Password);
    token->setPlaceholderText("留空保留已保存令牌");
    auto tokenState = new QLabel;
    tokenState->setStyleSheet("QLabel { background:rgba(148,136,220,36); color:#9488dc; border-radius:10px; padding:2px 9px; }");
    auto tokenRow = new QHBoxLayout;
    tokenRow->setSpacing(10);
    tokenRow->addWidget(tokenState);
    tokenRow->addWidget(token, 1);
    form->addRow(SettingControls::label("访问令牌"), tokenRow);
    auto refreshTokenState = [tokenState] {
        try {
            const auto saved = CloudProfile::current().token;
            tokenState->setText(saved.isEmpty() ? "未保存访问令牌" : "已保存 · ••••••••");
        } catch (...) { tokenState->setText("已保存的访问令牌无法读取，请重新填写"); }
    };
    refreshTokenState();
    auto ca = new QLineEdit(settings.value("cloud/ca").toString());
    ca->setReadOnly(true);
    ca->setPlaceholderText("公有证书（如 Let's Encrypt）保持留空；私有证书可选择");
    form->addRow(SettingControls::label("信任证书"), ca);
    auto caBtns = new QHBoxLayout;
    auto choose = new SettingButton("选择证书");
    auto clearCa = new SettingButton("清除证书（使用公有证书）");
    clearCa->setStyleSheet("QPushButton { background:transparent; border:0; color:#9ba3b0; } QPushButton:hover { color:#edf0f5; }");
    caBtns->addWidget(choose);
    caBtns->addWidget(clearCa);
    caBtns->addStretch();
    form->addRow(QString(), caBtns);
    connect(clearCa, &QPushButton::clicked, this, [ca] { ca->clear(); });
    connect(choose, &QPushButton::clicked, this, [this, ca] {
        auto path = QFileDialog::getOpenFileName(this, "选择云端证书", {}, "证书 (*.crt *.pem)");
        if (!path.isEmpty())
            ca->setText(path);
    });
    auto status =
        new QLabel("连接修改测试成功后一次应用；停用云端可直接在本机生效。尚未应用的修改不会影响当前连接。");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    form->addRow(status);
    auto test = new SettingButton("测试并应用");
    test->setObjectName("cloudTestApply");
    test->setStyleSheet("QPushButton { background:#9488dc; color:#10161c; border:0; border-radius:6px; padding:7px 11px; font-weight:600; } QPushButton:disabled { background:#343c4a; color:#9ba3b0; }");
    auto connectionActions = new QHBoxLayout;
    connectionActions->setSpacing(10);
    connectionActions->addWidget(test);
    connectionActions->addWidget(setup);
    connectionActions->addStretch();
    form->addRow(connectionActions);
    auto attempt = QSharedPointer<quint64>::create(0);
    auto invalidateTest = [test, attempt] {
        ++*attempt;
        test->setEnabled(true);
    };
    for (auto field : {host, token, ca})
        connect(field, &QLineEdit::textChanged, this, invalidateTest);
    connect(port, &QSpinBox::valueChanged, this, invalidateTest);
    connect(enabled, &QCheckBox::toggled, this, [test, attempt](bool checked) {
        ++*attempt;
        test->setEnabled(true);
        test->setText(checked ? "测试并应用" : "停用云端");
    });
    test->setText(enabled->isChecked() ? "测试并应用" : "停用云端");
    connect(test, &QPushButton::clicked, this, [=] {
        const auto operation = ++*attempt;
        // Disabling is a local operation, including when credentials or TLS are unusable.
        if (!enabled->isChecked()) {
            QSettings saved;
            const auto before = saved.value("cloud/enabled");
            saved.setValue("cloud/enabled", false);
            saved.sync();
            if (saved.status() != QSettings::NoError) {
                saved.setValue("cloud/enabled", before);
                status->setText("停用设置保存失败，请检查本地数据目录");
                return;
            }
            CloudConnection::instance()->notifySettingsChanged();
            status->setText("个人云端已停用，原连接配置和待同步修改已保留");
            return;
        }
        CloudProfile candidate;
        candidate.host = host->text().trimmed();
        candidate.port = port->value();
        candidate.enabled = enabled->isChecked();
        candidate.token = token->text().trimmed();
        try {
            if (candidate.token.isEmpty())
                candidate.token = CloudProfile::current().token;
        } catch (...) {
            status->setText("无法读取原令牌，请重新填写");
            return;
        }
        if (!ca->text().isEmpty()) {
            QFile f(QFileInfo(ca->text()).isRelative() ? Paths::data(ca->text()) : ca->text());
            if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024) {
                status->setText("证书无法读取或过大");
                return;
            }
            candidate.ca = f.readAll();
        }
        QString error;
        candidate.url(&error, true);
        if (!error.isEmpty()) {
            status->setText(error);
            return;
        }
        test->setEnabled(false);
        status->setText("正在测试候选连接…");
        QPointer<CloudSettings> guard(this);
        CloudConnection::instance()->testProfile(
            candidate, [=](const QJsonObject &result, const QString &failure) {
                if (!guard || operation != *attempt)
                    return;
                test->setEnabled(true);
                if (!failure.isEmpty()) {
                    status->setText(failure + "；原连接设置保持有效");
                    return;
                }
                QString error;
                const auto before = CloudConnection::identity();
                if (!candidate.apply(&error)) {
                    status->setText(error);
                    return;
                }
                token->clear();
                refreshTokenState();
                ca->setText(QSettings().value("cloud/ca").toString());
                host->setText(QSettings().value("cloud/host").toString());
                if (before != CloudConnection::identity())
                    CloudConnection::instance()->notifySettingsChanged();
                status->setText(CloudProfile::healthText(result));
            });
    });
    form = maintenanceForm;
    auto maintenanceActions = new QWidget;
    auto maintenanceFlow = new MaintenanceFlow(maintenanceActions);
    for (const auto &action : QStringList{"立即同步", "处理同步冲突", "服务器恢复后重新协商同步"}) {
        auto button = new SettingButton(action);
        if (action == "服务器恢复后重新协商同步") {
            button->setObjectName("cloudReconnect");
            button->setParent(maintenanceActions);
            button->hide();
        } else {
            if (action == "处理同步冲突") button->setText("处理冲突");
            maintenanceFlow->addWidget(button);
        }
        connect(button, &QPushButton::clicked, this, [this, action] {
            auto connection = CloudConnection::instance();
            if (action == "立即同步")
                emit connection->syncRequested();
            else if (action == "处理同步冲突")
                emit connection->conflictsRequested();
            else if (QMessageBox::question(this, "重新协商同步",
                                           "确认服务器已恢复备份或更换数据集后使用。将备份同步状态，并保留本"
                                           "地数据和未提交修改。继续？") == QMessageBox::Yes)
                emit connection->reconnectRequested();
        });
    }
    auto migrate = new SettingButton("迁移上云");
    migrate->setObjectName("cloudMigrateV2");
    maintenanceFlow->addWidget(migrate);
    form->addRow(maintenanceActions);
    connect(migrate, &QPushButton::clicked, CloudConnection::instance(), &CloudConnection::migrateRequested);

    form = mpForm;
    qobject_cast<QGroupBox *>(form->parentWidget())->setTitle(QString());
    auto mpHeader = new QHBoxLayout;
    auto mpTitle = new QLabel("小程序接入");
    auto mpTitleFont = mpTitle->font();
    mpTitleFont.setBold(true);
    mpTitle->setFont(mpTitleFont);
    auto loadMp = new SettingButton("读取小程序设置");
    loadMp->setObjectName("cloudLoadMpConfig");
    auto saveMp = new SettingButton("保存小程序设置");
    saveMp->setObjectName("cloudSaveMpConfig");
    mpHeader->addWidget(mpTitle);
    mpHeader->addStretch();
    mpHeader->addWidget(loadMp);
    mpHeader->addWidget(saveMp);
    form->insertRow(0, mpHeader);

    auto wxAppId = new QLineEdit;
    wxAppId->setObjectName("cloudWxAppId");
    wxAppId->setPlaceholderText("个人微信小程序 AppID（wx...）");
    auto appIdFont = wxAppId->font();
    appIdFont.setFamilies({"Cascadia Code", "JetBrains Mono", "Consolas"});
    appIdFont.setStyleHint(QFont::Monospace);
    wxAppId->setFont(appIdFont);
    form->addRow(SettingControls::label("小程序 AppID"), wxAppId);

    const auto wxAppSecret = credentialField(form, "appSecret", "小程序 Secret", "cloudWxAppSecret");

    m_refreshers.append(bindConfig(this, form, loadMp, saveMp, "/v1/miniprogram/config", {wxAppSecret}, {wxAppId},
        [=](const QJsonObject &r, const std::function<bool(QWidget *)> &writable) { if (writable(wxAppId)) wxAppId->setText(r["appId"].toString()); },
        [=] { return QJsonObject{{"appId", wxAppId->text().trimmed()}}; }));

    form = connectionForm;
    auto pairRow = new QHBoxLayout;
    auto genPair = new SettingButton("生成小程序配对码");
    genPair->setObjectName("cloudGeneratePairCode");
    auto pairCard = new QFrame;
    pairCard->setObjectName("cloudPairCodeCard");
    pairCard->setStyleSheet(QString("QFrame#cloudPairCodeCard { background:%1; border:1px solid %2; border-radius:8px; }")
                               .arg(UiPalette::Raised.name(), UiPalette::Line.name()));
    auto pairLayout = new QVBoxLayout(pairCard);
    pairLayout->setContentsMargins(16, 12, 16, 12);
    auto pairDisplay = new QLabel;
    pairDisplay->setObjectName("cloudPairCodeDisplay");
    pairDisplay->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto pairFont = pairDisplay->font();
    pairFont.setFamily("Consolas");
    pairFont.setStyleHint(QFont::Monospace);
    pairFont.setPointSize(22);
    pairFont.setBold(true);
    pairDisplay->setFont(pairFont);
    auto pairRemaining = new QLabel;
    pairRemaining->setObjectName("cloudPairCodeRemaining");
    pairRemaining->setProperty("role", "muted");
    pairLayout->addWidget(pairDisplay);
    pairLayout->addWidget(pairRemaining);
    pairCard->hide();
    pairRow->addWidget(genPair);
    pairRow->addWidget(pairCard, 1);
    form->addRow(SettingControls::label("多端配对"), pairRow);
    auto pairTimer = new QTimer(this);
    pairTimer->setObjectName("cloudPairCodeTimer");
    pairTimer->setInterval(250);
    auto pairOperation = QSharedPointer<quint64>::create(0);
    auto clearPair = [=] {
        pairTimer->stop();
        pairCard->hide();
        pairCard->setProperty("expiresAt", 0);
        pairDisplay->clear();
        pairRemaining->clear();
    };
    auto updatePair = [=] {
        const auto seconds = pairCard->property("expiresAt").toLongLong() - QDateTime::currentSecsSinceEpoch();
        if (seconds <= 0) {
            clearPair();
            status->setText("配对码已过期，请重新生成");
            return;
        }
        pairRemaining->setText(QString("剩余 %1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0')));
    };
    connect(pairTimer, &QTimer::timeout, this, updatePair);
    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, [=] {
        ++*pairOperation;
        clearPair();
        genPair->setEnabled(true);
    });

    auto devicesList = new SettingsListWidget;
    devicesList->setObjectName("cloudDevicesList");
    SettingControls::configureList(devicesList);
    form->addRow(SettingControls::label("已绑定设备"), devicesList);

    auto devBtns = new QHBoxLayout;
    auto refreshDev = new SettingButton("刷新设备");
    refreshDev->setObjectName("cloudRefreshDevices");
    auto revokeDev = new SettingButton("解绑设备");
    revokeDev->setObjectName("cloudRevokeDevice");
    devBtns->addWidget(refreshDev);
    devBtns->addWidget(revokeDev);
    devBtns->addStretch();
    form->addRow(QString(), devBtns);

    struct DeviceState { quint64 generation = 0; quint64 load = 0; bool revoking = false; };
    auto deviceState = QSharedPointer<DeviceState>::create();
    QPointer<CloudSettings> deviceGuard(this);
    auto updateRevoke = [=] {
        auto item = devicesList->currentItem();
        revokeDev->setEnabled(CloudConnection::enabled() && !deviceState->revoking && item && item->isSelected() &&
                              !item->data(Qt::UserRole).toString().isEmpty());
    };
    connect(devicesList, &QListWidget::itemSelectionChanged, this, updateRevoke);
    updateRevoke();
    auto loadDevices = [=] {
        if (!CloudConnection::enabled()) {
            devicesList->clear();
            updateRevoke();
            return;
        }
        const auto generation = deviceState->generation;
        const auto load = ++deviceState->load;
        CloudConnection::instance()->requestMethod("GET", "/v1/devices", {}, [=](const QJsonObject &r, const QString &err) {
            if (!deviceGuard || generation != deviceState->generation || load != deviceState->load) return;
            if (!err.isEmpty()) {
                status->setText(err);
                return;
            }
            devicesList->clear();
            for (const auto &v : r["devices"].toArray()) {
                const auto d = v.toObject();
                if (d["revoked"].toBool())
                    continue;
                const auto name = d["name"].toString();
                const auto lastSeen = d["lastSeen"].toInteger();
                const auto time = lastSeen > 0 ? QDateTime::fromSecsSinceEpoch(lastSeen).toString("yyyy-MM-dd HH:mm:ss") : QString();
                auto *item = new QListWidgetItem(name + (time.isEmpty() ? QString() : " " + time));
                item->setData(Qt::UserRole, d["id"].toString());
                item->setData(Qt::UserRole + 1, name);
                devicesList->addItem(item);
                auto row = new QWidget;
                auto rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(4, 2, 4, 2);
                auto nameLabel = new QLabel(name);
                nameLabel->setTextFormat(Qt::PlainText);
                rowLayout->addWidget(nameLabel, 1);
                if (!time.isEmpty()) {
                    auto timeLabel = new QLabel(time);
                    timeLabel->setProperty("role", "muted");
                    rowLayout->addWidget(timeLabel);
                }
                item->setSizeHint(row->sizeHint());
                devicesList->setItemWidget(item, row);
            }
            updateRevoke();
        });
    };
    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, [=] {
        ++deviceState->generation;
        ++deviceState->load;
        deviceState->revoking = false;
        devicesList->clear();
        updateRevoke();
    });
    connect(genPair, &QPushButton::clicked, this, [=] {
        if (!CloudConnection::enabled()) {
            status->setText("请先启用个人云端");
            return;
        }
        clearPair();
        genPair->setEnabled(false);
        const auto operation = ++*pairOperation;
        QPointer<CloudSettings> guard(this);
        CloudConnection::instance()->requestMethod("POST", "/v1/devices/pair-code", {}, [=](const QJsonObject &r, const QString &err) {
            if (!guard || operation != *pairOperation) return;
            genPair->setEnabled(true);
            if (!err.isEmpty()) {
                status->setText(err);
                return;
            }
            const auto code = r["code"].toString();
            const auto expiresAt = r["expiresAt"].toInteger();
            if (!QRegularExpression("^[0-9]{6}$").match(code).hasMatch() || expiresAt <= QDateTime::currentSecsSinceEpoch()) {
                status->setText("服务器未返回有效配对码，请重新生成");
                return;
            }
            pairCard->setProperty("expiresAt", expiresAt);
            pairDisplay->setText(code);
            updatePair();
            pairCard->show();
            pairTimer->start();
            status->setText("请在小程序中输入配对码");
        });
    });
    connect(refreshDev, &QPushButton::clicked, this, loadDevices);
    connect(revokeDev, &QPushButton::clicked, this, [=] {
        if (!CloudConnection::enabled() || deviceState->revoking) return;
        auto *item = devicesList->currentItem();
        if (!item || !item->isSelected()) return;
        const auto id = item->data(Qt::UserRole).toString();
        const auto name = item->data(Qt::UserRole + 1).toString();
        if (id.isEmpty()) return;
        const auto generation = deviceState->generation;
        QMessageBox confirmation(QMessageBox::Warning, "解绑设备", name + "\n解绑后，此设备将无法访问当前云端",
                                 QMessageBox::NoButton, this);
        confirmation.setTextFormat(Qt::PlainText);
        auto confirm = confirmation.addButton("解绑", QMessageBox::AcceptRole);
        auto cancel = confirmation.addButton("取消", QMessageBox::RejectRole);
        confirmation.setDefaultButton(cancel);
        confirmation.setEscapeButton(cancel);
        confirmation.exec();
        if (!deviceGuard || generation != deviceState->generation || !CloudConnection::enabled() ||
            deviceState->revoking || confirmation.clickedButton() != confirm) return;
        deviceState->revoking = true;
        updateRevoke();
        CloudConnection::instance()->requestMethod("DELETE", "/v1/devices/" + id, {}, [=](const QJsonObject &result, const QString &err) {
            if (!deviceGuard || generation != deviceState->generation) return;
            deviceState->revoking = false;
            updateRevoke();
            if (!err.isEmpty()) {
                status->setText(err);
                return;
            }
            if (!result["ok"].isBool()) {
                status->setText("设备解绑响应无效");
                return;
            }
            status->setText(result["ok"].toBool() ? "设备已解绑" : "本次无变更");
            loadDevices();
        });
    });
    connect(CloudConnection::instance(), &CloudConnection::status, status, &QLabel::setText);

    form = aiForm;
    qobject_cast<QGroupBox *>(form->parentWidget())->setTitle(QString());
    auto aiHeader = new QHBoxLayout;
    auto aiTitle = new QLabel("AI 与简报");
    auto aiTitleFont = aiTitle->font();
    aiTitleFont.setBold(true);
    aiTitle->setFont(aiTitleFont);
    auto loadAi = new SettingButton("读取云端 AI 设置");
    loadAi->setObjectName("cloudLoadAiConfig");
    auto saveAi = new SettingButton("保存 AI 助手设置");
    saveAi->setObjectName("cloudSaveAiConfig");
    auto testAi = new SettingButton("测试已保存的连接");
    testAi->setObjectName("cloudTestAiConnection");
    aiHeader->addWidget(aiTitle);
    aiHeader->addStretch();
    aiHeader->addWidget(testAi);
    aiHeader->addWidget(loadAi);
    aiHeader->addWidget(saveAi);
    form->insertRow(0, aiHeader);
    const auto aiKey = credentialField(form, "apiKey", "DeepSeek Key", "cloudAiApiKey");

    auto briefEnabled = new QCheckBox("启用每日简报");
    briefEnabled->setObjectName("cloudDailyBriefEnabled");
    briefEnabled->setChecked(true);
    auto briefTime = new QTimeEdit(QTime(8, 0));
    briefTime->setObjectName("cloudDailyBriefTime");
    briefTime->setDisplayFormat("HH:mm");
    auto briefRow = new QHBoxLayout;
    briefRow->setSpacing(10);
    briefRow->addWidget(briefEnabled);
    briefRow->addWidget(SettingControls::label("简报时间"));
    briefRow->addWidget(briefTime);
    briefRow->addStretch();
    form->addRow(briefRow);

    auto briefTimeWarning = new QLabel;
    briefTimeWarning->setTextFormat(Qt::PlainText);
    briefTimeWarning->setWordWrap(true);
    form->addRow(briefTimeWarning);

    auto webSearch = new QCheckBox("允许助手联网搜索");
    webSearch->setObjectName("cloudWebSearchEnabled");
    webSearch->setChecked(true);
    form->addRow(webSearch);

    m_refreshers.append(bindConfig(this, form, loadAi, saveAi, "/v1/agent/config", {aiKey}, {briefEnabled, briefTime, webSearch},
        [=](const QJsonObject &r, const std::function<bool(QWidget *)> &writable) {
            if (writable(briefEnabled)) briefEnabled->setChecked(r["dailyBriefEnabled"].toBool(true));
            if (writable(briefTime)) {
                const QSignalBlocker blocker(briefTime);
                auto time = QTime::fromString(r["dailyBriefTime"].toString("08:00"), "HH:mm");
                briefTime->setTime(time.isValid() ? time : QTime(8, 0));
            }
            briefTimeWarning->setText(r["dailyBriefTimeWarning"].toString());
            if (writable(webSearch)) webSearch->setChecked(r["webSearchEnabled"].toBool(true));
        },
        [=] { return QJsonObject{{"dailyBriefEnabled", briefEnabled->isChecked()},
                                {"dailyBriefTime", briefTime->time().toString("HH:mm")},
                                {"webSearchEnabled", webSearch->isChecked()}}; }));

    auto aiTestStatus = new QLabel;
    aiTestStatus->setObjectName("cloudTestAiStatus");
    aiTestStatus->setTextFormat(Qt::PlainText);
    aiTestStatus->setWordWrap(true);
    form->addRow(aiTestStatus);
    QPointer<CloudSettings> aiGuard(this);
    auto aiTestGeneration = QSharedPointer<quint64>::create(0);
    connect(testAi, &QPushButton::clicked, this, [=] {
        if (!CloudConnection::enabled()) { aiTestStatus->setText("请先启用个人云端"); return; }
        const auto generation = ++*aiTestGeneration;
        testAi->setEnabled(false);
        aiTestStatus->setText("正在测试服务器已保存的 DeepSeek 设置…");
        CloudConnection::instance()->requestMethod("POST", "/v1/agent/test", {}, [=](const QJsonObject &result, const QString &error) {
            if (!aiGuard || generation != *aiTestGeneration) return;
            testAi->setEnabled(true);
            aiTestStatus->setText(error.isEmpty() ? result["message"].toString() : error);
        });
    });
    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, [=] {
        ++*aiTestGeneration;
        testAi->setEnabled(true);
        aiTestStatus->clear();
    });

    form = siteForm;
    auto siteTitle = new QLineEdit;
    siteTitle->setObjectName("cloudSiteTitle");
    form->addRow(SettingControls::label("站点标题"), siteTitle);

    auto siteSubtitle = new QLineEdit;
    siteSubtitle->setObjectName("cloudSiteSubtitle");
    form->addRow(SettingControls::label("副标题"), siteSubtitle);

    auto siteOwner = new QLineEdit;
    siteOwner->setObjectName("cloudSiteOwner");
    form->addRow(SettingControls::label("署名"), siteOwner);

    auto siteIcp = new QLineEdit;
    siteIcp->setObjectName("cloudSiteIcp");
    form->addRow(SettingControls::label("ICP 备案号"), siteIcp);

    auto siteMps = new QLineEdit;
    siteMps->setObjectName("cloudSiteMps");
    siteMps->setPlaceholderText("可选：公安联网备案号（如 京公网安备 xxxxx号）");
    form->addRow(SettingControls::label("公安备案号"), siteMps);

    auto siteBtns = new QHBoxLayout;
    auto loadSite = new SettingButton("读取备案主页设置");
    loadSite->setObjectName("cloudLoadSiteConfig");
    auto saveSite = new SettingButton("保存备案主页设置");
    saveSite->setObjectName("cloudSaveSiteConfig");
    siteBtns->addStretch();
    siteBtns->addWidget(loadSite);
    siteBtns->addWidget(saveSite);
    form->addRow(QString(), siteBtns);

    m_refreshers.append(bindConfig(this, form, loadSite, saveSite, "/v1/site/config", {}, {siteTitle, siteSubtitle, siteOwner, siteIcp, siteMps},
        [=](const QJsonObject &r, const std::function<bool(QWidget *)> &writable) {
            if (writable(siteTitle)) siteTitle->setText(r["siteTitle"].toString());
            if (writable(siteSubtitle)) siteSubtitle->setText(r["siteSubtitle"].toString());
            if (writable(siteOwner)) siteOwner->setText(r["ownerName"].toString());
            if (writable(siteIcp)) siteIcp->setText(r["icpNumber"].toString());
            if (writable(siteMps)) siteMps->setText(r["mpsNumber"].toString());
        },
        [=] { return QJsonObject{{"siteTitle", siteTitle->text().trimmed()},
                                {"siteSubtitle", siteSubtitle->text().trimmed()},
                                {"ownerName", siteOwner->text().trimmed()},
                                {"icpNumber", siteIcp->text().trimmed()},
                                {"mpsNumber", siteMps->text().trimmed()}}; }));

    form = wecomForm;
    qobject_cast<QGroupBox *>(form->parentWidget())->setTitle(QString());
    auto wecomHeader = new QHBoxLayout;
    auto wecomTitle = new QLabel("企微通知（企业微信通知）");
    auto wecomTitleFont = wecomTitle->font();
    wecomTitleFont.setBold(true);
    wecomTitle->setFont(wecomTitleFont);
    auto wecomEnabled = new QCheckBox("启用推送与回调");
    wecomEnabled->setObjectName("cloudWecomEnabled");
    wecomHeader->addWidget(wecomTitle);
    wecomHeader->addStretch();
    wecomHeader->addWidget(wecomEnabled);
    form->insertRow(0, wecomHeader);
    auto wecomFields = new QWidget;
    wecomFields->setObjectName("cloudWecomFields");
    auto wecomFieldsForm = SettingControls::form(wecomFields);
    wecomFieldsForm->setContentsMargins(0, 0, 0, 0);
    form->addRow(wecomFields);
    auto wecomOpacity = new QGraphicsOpacityEffect(wecomFields);
    wecomFields->setGraphicsEffect(wecomOpacity);
    auto updateWecomAppearance = [=](bool enabled) { wecomOpacity->setOpacity(enabled ? 1.0 : 0.8); };
    connect(wecomEnabled, &QCheckBox::toggled, this, updateWecomAppearance);
    updateWecomAppearance(wecomEnabled->isChecked());

    auto wecomCorpId = new QLineEdit;
    wecomCorpId->setObjectName("cloudWecomCorpId");
    wecomFieldsForm->addRow(SettingControls::label("企微 CorpID"), wecomCorpId);

    auto wecomAgentId = new QLineEdit;
    wecomAgentId->setObjectName("cloudWecomAgentId");
    wecomFieldsForm->addRow(SettingControls::label("企微 AgentId"), wecomAgentId);

    auto wecomToUser = new QLineEdit;
    wecomToUser->setObjectName("cloudWecomToUser");
    wecomFieldsForm->addRow(SettingControls::label("企微 UserID"), wecomToUser);

    const auto wecomSecret = credentialField(wecomFieldsForm, "secret", "企微 Secret", "cloudWecomSecret");
    const auto wecomToken = credentialField(wecomFieldsForm, "callbackToken", "回调 Token", "cloudWecomToken");
    const auto wecomAesKey = credentialField(wecomFieldsForm, "encodingAesKey", "回调 AESKey", "cloudWecomAesKey");

    auto wecomBtns = new QHBoxLayout;
    auto loadWecom = new SettingButton("读取企微设置");
    loadWecom->setObjectName("cloudLoadWecomConfig");
    auto saveWecom = new SettingButton("保存企微设置");
    saveWecom->setObjectName("cloudSaveWecomConfig");
    auto testWecom = new SettingButton("发送测试推送");
    testWecom->setObjectName("cloudTestWecomPush");
    wecomBtns->addWidget(loadWecom);
    wecomBtns->addWidget(saveWecom);
    wecomBtns->addWidget(testWecom);
    wecomBtns->addStretch();
    form->addRow(QString(), wecomBtns);

    m_refreshers.append(bindConfig(this, form, loadWecom, saveWecom, "/v1/wecom/config", {wecomSecret, wecomToken, wecomAesKey}, {wecomEnabled, wecomCorpId, wecomAgentId, wecomToUser},
        [=](const QJsonObject &r, const std::function<bool(QWidget *)> &writable) {
            if (writable(wecomEnabled)) wecomEnabled->setChecked(r["enabled"].toBool(false));
            if (writable(wecomCorpId)) wecomCorpId->setText(r["corpId"].toString());
            if (writable(wecomAgentId)) wecomAgentId->setText(QString::number(r["agentId"].toInt()));
            if (writable(wecomToUser)) wecomToUser->setText(r["toUser"].toString());
        },
        [=] { return QJsonObject{{"enabled", wecomEnabled->isChecked()},
                                {"corpId", wecomCorpId->text().trimmed()},
                                {"agentId", wecomAgentId->text().trimmed().toInt()},
                                {"toUser", wecomToUser->text().trimmed()}}; }));
    connect(testWecom, &QPushButton::clicked, this, [status] {
        if (!CloudConnection::enabled()) { status->setText("请先启用个人云端"); return; }
        CloudConnection::instance()->requestMethod("POST", "/v1/wecom/test", QJsonObject{}, [status](const QJsonObject &, const QString &err) {
            status->setText(err.isEmpty() ? "测试消息已推送到企业微信" : err);
        });
    });

    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, [=] {
        QSettings s;
        enabled->setChecked(s.value("cloud/enabled", false).toBool());
        host->setText(s.value("cloud/host").toString());
        port->setValue(s.value("cloud/port", 443).toInt());
        ca->setText(s.value("cloud/ca").toString());
        refreshTokenState();
    });
    connect(CloudConnection::instance(), &CloudConnection::settingsChanged, this, [this] {
        QTimer::singleShot(0, this, &CloudSettings::refreshConfig);
    });
    QTimer::singleShot(0, this, &CloudSettings::refreshConfig);
}


void CloudSettings::refreshConfig() {
    if (!CloudConnection::enabled()) return;
    for (const auto &refresh : m_refreshers) refresh();
}
