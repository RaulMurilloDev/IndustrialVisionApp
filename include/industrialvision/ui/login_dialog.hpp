#pragma once

#include <string>

#include <QDialog>
#include <QString>

#include "industrialvision/database/repositories.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

namespace industrialvision::ui {

struct SignedInUser {
    QString username;
    QString display_name;
    QString role;
};

constexpr int kMinimumPasswordLength = 4;

// Local sign-in: user name + password, first-run account creation and recovery through the
// account's security question. Passwords are stored as plain text by design (local-only accounts);
// accounts created by older versions may still hold a PBKDF2 value, which is verified transparently.
class LoginDialog : public QDialog {
public:
    explicit LoginDialog(database::UserRepository& users, QWidget* parent = nullptr);

    const SignedInUser& user() const { return user_; }

    static bool passwordMatches(const std::string& stored, const QString& entered);

private:
    enum Page { LoginPage = 0, SetupPage = 1, RecoveryPage = 2 };

    void buildLoginPage();
    void buildSetupPage();
    void buildRecoveryPage();
    void showPage(Page page);
    void attemptLogin();
    void createFirstAccount();
    void findRecoveryQuestion();
    void resetPassword();
    void finish(const database::UserRecord& record);

    database::UserRepository& users_;
    SignedInUser user_;
    QStackedWidget* stack_ = nullptr;
    QLabel* subtitle_ = nullptr;

    QLineEdit* login_username_ = nullptr;
    QLineEdit* login_password_ = nullptr;
    QLabel* login_error_ = nullptr;

    QLineEdit* setup_username_ = nullptr;
    QLineEdit* setup_password_ = nullptr;
    QLineEdit* setup_confirm_ = nullptr;
    QComboBox* setup_question_ = nullptr;
    QLineEdit* setup_answer_ = nullptr;
    QLabel* setup_error_ = nullptr;

    QLineEdit* recovery_username_ = nullptr;
    QLabel* recovery_question_ = nullptr;
    QLineEdit* recovery_question_edit_ = nullptr;
    QLineEdit* recovery_answer_ = nullptr;
    QLineEdit* recovery_password_ = nullptr;
    QLineEdit* recovery_confirm_ = nullptr;
    QPushButton* recovery_find_ = nullptr;
    QPushButton* recovery_reset_ = nullptr;
    QLabel* recovery_error_ = nullptr;
    QWidget* recovery_answer_group_ = nullptr;
    std::string recovery_user_;
};

}  // namespace industrialvision::ui
