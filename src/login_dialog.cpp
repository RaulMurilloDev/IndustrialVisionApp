#include "industrialvision/ui/login_dialog.hpp"

#include <QByteArray>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QStringList>
#include <QVBoxLayout>
#include <QtNetwork/QPasswordDigestor>

namespace industrialvision::ui {

namespace {

QLabel* makeErrorLabel(const QString& object_name, QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setObjectName(object_name);
    label->setWordWrap(true);
    label->setStyleSheet("color: #ff8f8f; font-weight: 600;");
    return label;
}

QLineEdit* makePasswordEdit(const QString& object_name, QWidget* parent) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName(object_name);
    edit->setEchoMode(QLineEdit::Password);
    return edit;
}

QString normalizedAnswer(const QString& answer) {
    return answer.trimmed().toLower();
}

}  // namespace

bool LoginDialog::passwordMatches(const std::string& stored, const QString& entered) {
    const QString value = QString::fromStdString(stored);
    if (!value.startsWith(QStringLiteral("pbkdf2_sha256$"))) {
        return value == entered;
    }
    const QStringList parts = value.split('$');
    if (parts.size() != 4) {
        return false;
    }
    bool ok = false;
    const int iterations = parts[1].toInt(&ok);
    if (!ok || iterations <= 0) {
        return false;
    }
    const QByteArray salt = QByteArray::fromHex(parts[2].toLatin1());
    const QByteArray expected = QByteArray::fromHex(parts[3].toLatin1());
    const QByteArray derived = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, entered.toUtf8(), salt, iterations, expected.size());
    return !expected.isEmpty() && derived == expected;
}

LoginDialog::LoginDialog(database::UserRepository& users, QWidget* parent)
    : QDialog(parent), users_(users) {
    setObjectName("loginDialog");
    setWindowTitle("IndustrialVision | Sign in");
    setModal(true);
    setMinimumWidth(440);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    auto* title = new QLabel("INDUSTRIAL VISION", this);
    title->setObjectName("brand");
    layout->addWidget(title);
    subtitle_ = new QLabel(this);
    subtitle_->setObjectName("loginSubtitle");
    subtitle_->setWordWrap(true);
    layout->addWidget(subtitle_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("loginStack");
    layout->addWidget(stack_);
    buildLoginPage();
    buildSetupPage();
    buildRecoveryPage();

    std::vector<database::UserRecord> existing;
    const bool has_accounts = users_.listUsers(existing) && !existing.empty();
    showPage(has_accounts ? LoginPage : SetupPage);
}

void LoginDialog::showPage(Page page) {
    stack_->setCurrentIndex(page);
    switch (page) {
    case LoginPage:
        subtitle_->setText("Sign in to continue.");
        login_password_->clear();
        login_error_->clear();
        (login_username_->text().isEmpty() ? login_username_ : login_password_)->setFocus();
        break;
    case SetupPage:
        subtitle_->setText("Welcome. Create the first account; it will be the administrator.");
        setup_username_->setFocus();
        break;
    case RecoveryPage:
        subtitle_->setText("Recover your password with your security question.");
        recovery_error_->clear();
        recovery_username_->setText(login_username_->text());
        recovery_answer_group_->setVisible(false);
        recovery_find_->setVisible(true);
        recovery_username_->setEnabled(true);
        recovery_user_.clear();
        recovery_username_->setFocus();
        break;
    }
}

void LoginDialog::buildLoginPage() {
    auto* page = new QWidget(stack_);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    login_username_ = new QLineEdit(page);
    login_username_->setObjectName("loginUsername");
    login_password_ = makePasswordEdit("loginPassword", page);
    form->addRow("User name", login_username_);
    form->addRow("Password", login_password_);
    layout->addLayout(form);
    login_error_ = makeErrorLabel("loginError", page);
    layout->addWidget(login_error_);

    auto* buttons = new QHBoxLayout;
    auto* forgot = new QPushButton("Forgot password?", page);
    forgot->setObjectName("forgotPasswordButton");
    forgot->setFlat(true);
    auto* exit_button = new QPushButton("Exit", page);
    exit_button->setObjectName("loginExitButton");
    auto* sign_in = new QPushButton("Sign In", page);
    sign_in->setObjectName("loginButton");
    sign_in->setDefault(true);
    buttons->addWidget(forgot);
    buttons->addStretch();
    buttons->addWidget(exit_button);
    buttons->addWidget(sign_in);
    layout->addLayout(buttons);

    connect(sign_in, &QPushButton::clicked, this, [this] { attemptLogin(); });
    connect(login_password_, &QLineEdit::returnPressed, this, [this] { attemptLogin(); });
    connect(login_username_, &QLineEdit::returnPressed, login_password_,
            qOverload<>(&QWidget::setFocus));
    connect(forgot, &QPushButton::clicked, this, [this] { showPage(RecoveryPage); });
    connect(exit_button, &QPushButton::clicked, this, &QDialog::reject);
    stack_->addWidget(page);
}

void LoginDialog::buildSetupPage() {
    auto* page = new QWidget(stack_);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    setup_username_ = new QLineEdit(page);
    setup_username_->setObjectName("setupUsername");
    setup_password_ = makePasswordEdit("setupPassword", page);
    setup_confirm_ = makePasswordEdit("setupConfirmPassword", page);
    setup_question_ = new QComboBox(page);
    setup_question_->setObjectName("setupQuestion");
    setup_question_->setEditable(true);
    setup_question_->addItems({"What is the name of your first pet?",
                               "What city were you born in?",
                               "What was your first school called?",
                               "What is your mother's maiden name?"});
    setup_answer_ = new QLineEdit(page);
    setup_answer_->setObjectName("setupAnswer");
    form->addRow("User name", setup_username_);
    form->addRow("Password", setup_password_);
    form->addRow("Confirm password", setup_confirm_);
    form->addRow("Security question", setup_question_);
    form->addRow("Answer", setup_answer_);
    layout->addLayout(form);
    setup_error_ = makeErrorLabel("setupError", page);
    layout->addWidget(setup_error_);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* exit_button = new QPushButton("Exit", page);
    exit_button->setObjectName("setupExitButton");
    auto* create = new QPushButton("Create Account", page);
    create->setObjectName("setupCreateButton");
    create->setDefault(true);
    buttons->addWidget(exit_button);
    buttons->addWidget(create);
    layout->addLayout(buttons);
    connect(create, &QPushButton::clicked, this, [this] { createFirstAccount(); });
    connect(exit_button, &QPushButton::clicked, this, &QDialog::reject);
    stack_->addWidget(page);
}

void LoginDialog::buildRecoveryPage() {
    auto* page = new QWidget(stack_);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    recovery_username_ = new QLineEdit(page);
    recovery_username_->setObjectName("recoveryUsername");
    form->addRow("User name", recovery_username_);
    layout->addLayout(form);

    recovery_answer_group_ = new QWidget(page);
    auto* group_layout = new QFormLayout(recovery_answer_group_);
    group_layout->setContentsMargins(0, 0, 0, 0);
    recovery_question_ = new QLabel(recovery_answer_group_);
    recovery_question_->setObjectName("recoveryQuestion");
    recovery_question_->setWordWrap(true);
    recovery_question_edit_ = new QLineEdit(recovery_answer_group_);
    recovery_question_edit_->setObjectName("recoveryQuestionInput");
    recovery_question_edit_->setPlaceholderText("Enter a new security question");
    recovery_answer_ = new QLineEdit(recovery_answer_group_);
    recovery_answer_->setObjectName("recoveryAnswer");
    recovery_password_ = makePasswordEdit("recoveryNewPassword", recovery_answer_group_);
    recovery_confirm_ = makePasswordEdit("recoveryConfirmPassword", recovery_answer_group_);
    group_layout->addRow("Security question", recovery_question_);
    group_layout->addRow("New security question", recovery_question_edit_);
    group_layout->addRow("Answer", recovery_answer_);
    group_layout->addRow("New password", recovery_password_);
    group_layout->addRow("Confirm new password", recovery_confirm_);
    layout->addWidget(recovery_answer_group_);
    recovery_error_ = makeErrorLabel("recoveryError", page);
    layout->addWidget(recovery_error_);

    auto* buttons = new QHBoxLayout;
    auto* back = new QPushButton("Back to sign in", page);
    back->setObjectName("recoveryBackButton");
    recovery_find_ = new QPushButton("Continue", page);
    recovery_find_->setObjectName("recoveryContinueButton");
    recovery_find_->setDefault(true);
    recovery_reset_ = new QPushButton("Reset Password", page);
    recovery_reset_->setObjectName("recoveryResetButton");
    buttons->addWidget(back);
    buttons->addStretch();
    buttons->addWidget(recovery_find_);
    buttons->addWidget(recovery_reset_);
    layout->addLayout(buttons);
    connect(back, &QPushButton::clicked, this, [this] { showPage(LoginPage); });
    connect(recovery_find_, &QPushButton::clicked, this, [this] { findRecoveryQuestion(); });
    connect(recovery_reset_, &QPushButton::clicked, this, [this] { resetPassword(); });
    stack_->addWidget(page);
}

void LoginDialog::finish(const database::UserRecord& record) {
    user_.username = QString::fromStdString(record.username);
    user_.display_name = QString::fromStdString(record.display_name);
    user_.role = QString::fromStdString(record.role);
    accept();
}

void LoginDialog::attemptLogin() {
    const std::string name = login_username_->text().trimmed().toStdString();
    const auto record = users_.findByUsername(name);
    if (name.empty() || !record.has_value() ||
        !passwordMatches(record->password_hash, login_password_->text())) {
        login_error_->setStyleSheet("color: #ff8f8f; font-weight: 600;");
        login_error_->setText("Incorrect user name or password.");
        login_password_->clear();
        login_password_->setFocus();
        return;
    }
    finish(*record);
}

void LoginDialog::createFirstAccount() {
    const QString name = setup_username_->text().trimmed();
    const QString question = setup_question_->currentText().trimmed();
    const QString answer = normalizedAnswer(setup_answer_->text());
    if (name.isEmpty() || question.isEmpty() || answer.isEmpty()) {
        setup_error_->setText("User name, security question and answer are required.");
        return;
    }
    if (setup_password_->text().size() < kMinimumPasswordLength) {
        setup_error_->setText(QString("The password needs at least %1 characters.").arg(kMinimumPasswordLength));
        return;
    }
    if (setup_password_->text() != setup_confirm_->text()) {
        setup_error_->setText("The passwords do not match.");
        return;
    }
    if (!users_.createUser(name.toStdString(), name.toStdString(), "Administrator",
                           setup_password_->text().toStdString(), question.toStdString(),
                           answer.toStdString())) {
        setup_error_->setText("The account could not be created.");
        return;
    }
    const auto record = users_.findByUsername(name.toStdString());
    if (!record.has_value()) {
        setup_error_->setText("The account could not be created.");
        return;
    }
    finish(*record);
}

void LoginDialog::findRecoveryQuestion() {
    recovery_error_->clear();
    const std::string name = recovery_username_->text().trimmed().toStdString();
    const auto record = users_.findByUsername(name);
    if (name.empty() || !record.has_value()) {
        recovery_error_->setText("There is no account with that user name.");
        return;
    }
    recovery_user_ = record->username;
    const bool has_security = !record->security_question.empty() && !record->security_answer.empty();
    if (has_security) {
        recovery_question_->setText(QString::fromStdString(record->security_question));
        recovery_question_->setVisible(true);
        recovery_question_edit_->setVisible(false);
    } else {
        recovery_question_->setText("This legacy account has no security question.");
        recovery_question_->setVisible(true);
        recovery_question_edit_->clear();
        recovery_question_edit_->setVisible(true);
    }
    recovery_username_->setEnabled(false);
    recovery_find_->setVisible(false);
    recovery_answer_group_->setVisible(true);
    recovery_answer_->setFocus();
}

void LoginDialog::resetPassword() {
    recovery_error_->clear();
    const auto record = users_.findByUsername(recovery_user_);
    if (recovery_user_.empty() || !record.has_value()) {
        recovery_error_->setText("There is no account with that user name.");
        return;
    }
    const bool legacy_account =
        record->security_question.empty() || record->security_answer.empty();
    if (legacy_account) {
        if (recovery_question_edit_->text().trimmed().isEmpty()) {
            recovery_error_->setText("Enter a new security question.");
            return;
        }
    } else if (normalizedAnswer(recovery_answer_->text()) !=
               normalizedAnswer(QString::fromStdString(record->security_answer))) {
        recovery_error_->setText("The answer is incorrect.");
        return;
    }
    if (recovery_answer_->text().trimmed().isEmpty()) {
        recovery_error_->setText("Enter a security-answer.");
        return;
    }
    if (recovery_password_->text().size() < kMinimumPasswordLength) {
        recovery_error_->setText(QString("The password needs at least %1 characters.").arg(kMinimumPasswordLength));
        return;
    }
    if (recovery_password_->text() != recovery_confirm_->text()) {
        recovery_error_->setText("The passwords do not match.");
        return;
    }
    const bool changed = legacy_account
        ? users_.updatePasswordAndSecurity(
              recovery_user_, recovery_password_->text().toStdString(),
              recovery_question_edit_->text().trimmed().toStdString(),
              recovery_answer_->text().trimmed().toLower().toStdString())
        : users_.updatePassword(recovery_user_, recovery_password_->text().toStdString());
    if (!changed) {
        recovery_error_->setText("The password could not be changed.");
        return;
    }
    login_username_->setText(QString::fromStdString(recovery_user_));
    showPage(LoginPage);
    login_error_->setStyleSheet("color: #8fe0b0; font-weight: 600;");
    login_error_->setText("Password changed. Sign in with the new password.");
}

}  // namespace industrialvision::ui
