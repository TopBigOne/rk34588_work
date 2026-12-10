#include "ui/buffer_mode_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

/**
 * @brief 构造
 * @param[in] currentModeKind  当前配置
 * @param[in] parent       父窗口
 * @note 第 1 步 标题；第 2 步 4 个选项（单选按钮 + 说明）；第 3 步 确定 / 取消
 */
BufferModeDialog::BufferModeDialog(FrameBufferModeKind currentModeKind, QWidget *parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("解码器输出图像的内存"));
    // 样式：黑底白字（和播放器窗口一致），单选按钮的圆圈（::indicator）放大，手指好点
    setStyleSheet(QStringLiteral(
            "QDialog { background-color: #202020; }"
            "QLabel { color: white; }"
            "QRadioButton { color: white; font-size: 36px; spacing: 20px; }"
            "QRadioButton::indicator { width: 48px; height: 48px; }"
            "QPushButton { font-size: 36px; min-height: 96px; min-width: 200px; color: white;"
            " background-color: #333333; border: 2px solid #888888; border-radius: 12px; }"
            "QPushButton:pressed { background-color: #555555; }"));

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(40, 40, 40, 40);
    mainLayout->setSpacing(16);

    // 第 1 步 标题和出处
    auto *titleLabel = new QLabel(
            QStringLiteral("选一种配置，从当前位置重新开始播放\n（《MPP 开发参考》3.3.2 图像内存分配以及交互模式）"), this);
    titleLabel->setStyleSheet(QStringLiteral("font-size: 30px; color: #E8A908;"));
    titleLabel->setWordWrap(true); // 太长时自动换行
    mainLayout->addWidget(titleLabel);

    // 第 2 步 4 个选项。QButtonGroup 默认"互斥"：选中一个，其他自动取消
    modeButtonGroup = new QButtonGroup(this);
    int modeIndex = 0;
    for (FrameBufferModeKind modeKind : kAllFrameBufferModeKinds) {
        // arg(数)：替换文字里的 %1；QString::fromUtf8：C 字符串（UTF-8）转 QString
        auto *modeRadioButton = new QRadioButton(
                QStringLiteral("%1. %2").arg(modeIndex + 1).arg(QString::fromUtf8(getFrameBufferModeTitle(modeKind))),
                this);
        auto *descriptionLabel = new QLabel(QString::fromUtf8(getFrameBufferModeDescription(modeKind)), this);
        descriptionLabel->setWordWrap(true);
        descriptionLabel->setStyleSheet(QStringLiteral("font-size: 26px; color: #BBBBBB; margin-left: 68px;"));
        modeButtonGroup->addButton(modeRadioButton, modeIndex); // 第二个参数是 id，getSelectedModeKind 用它找回配置
        if (modeKind == currentModeKind) {
            modeRadioButton->setChecked(true);
        }
        mainLayout->addSpacing(12);
        mainLayout->addWidget(modeRadioButton);
        mainLayout->addWidget(descriptionLabel);
        modeIndex++;
    }
    mainLayout->addStretch(1); // 多出来的高度放在选项和按钮之间

    // 第 3 步 确定 / 取消。accept() / reject()：关掉弹窗，让 exec() 分别返回 Accepted / Rejected
    auto *okButton = new QPushButton(QStringLiteral("确定"), this);
    auto *cancelButton = new QPushButton(QStringLiteral("取消"), this);
    connect(okButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(cancelButton);
    buttonLayout->addWidget(okButton);
    mainLayout->addLayout(buttonLayout);

    // 竖屏 1080×1920：弹窗占屏幕宽度的大部分，高度按内容
    resize(980, 1300);
}

/**
 * @brief 选中的配置
 * @return 配置
 * @note checkedId()：选中按钮的 id；一个都没选中时返回 -1，这时退回半内部
 */
FrameBufferModeKind BufferModeDialog::getSelectedModeKind() const {
    const int checkedIndex = modeButtonGroup->checkedId();
    constexpr int kModeCount = static_cast<int>(sizeof(kAllFrameBufferModeKinds) / sizeof(kAllFrameBufferModeKinds[0]));
    if (checkedIndex < 0 || checkedIndex >= kModeCount) {
        return FrameBufferModeKind::HalfInternal;
    }
    return kAllFrameBufferModeKinds[checkedIndex];
}
