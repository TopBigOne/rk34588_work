#include "ui/video_file_dialog.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

/**
 * @brief 构造
 * @param[in] currentFilePath  正在播的文件路径
 * @param[in] parent           父窗口
 * @note 第 1 步 找出目录里的视频文件；第 2 步 标题；第 3 步 文件列表；第 4 步 确定 / 取消
 */
VideoFileDialog::VideoFileDialog(const QString &currentFilePath, QWidget *parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("选择视频"));
    // 样式：深灰底白字（和「内存配置」弹窗一致）。
    // QListWidget::item 是列表的每一行：行高做到 96px，手指好点；:selected 是选中的那一行，用蓝底标出来
    setStyleSheet(QStringLiteral(
            "QDialog { background-color: #202020; }"
            "QLabel { color: white; }"
            "QListWidget { font-size: 36px; color: white; background-color: #2A2A2A;"
            " border: 2px solid #888888; border-radius: 12px; }"
            "QListWidget::item { min-height: 96px; padding-left: 20px; }"
            "QListWidget::item:selected { background-color: #0E83E3; color: white; }"
            "QPushButton { font-size: 36px; min-height: 96px; min-width: 200px; color: white;"
            " background-color: #333333; border: 2px solid #888888; border-radius: 12px; }"
            "QPushButton:pressed { background-color: #555555; }"));

    // 第 1 步 QFileInfo::absolutePath()：文件所在的目录（/data/av/jar/jar_1.mp4 → /data/av/jar）。
    //   QDir::entryInfoList(名字过滤, 类型过滤, 排序)：列出目录里的条目。
    //   QDir::Files 只要普通文件（不要子目录）；QDir::Name 按文件名排序，jar_1～jar_4 按顺序排
    const QString videoDirPath = QFileInfo(currentFilePath).absolutePath();
    const QStringList videoNameFilters = {QStringLiteral("*.mp4"), QStringLiteral("*.mkv"), QStringLiteral("*.flv"),
                                          QStringLiteral("*.mov")};
    const QFileInfoList videoFileInfos = QDir(videoDirPath).entryInfoList(videoNameFilters, QDir::Files, QDir::Name);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(40, 40, 40, 40);
    mainLayout->setSpacing(24);

    // 第 2 步 标题：说明列的是哪个目录、一共几个
    auto *titleLabel = new QLabel(
            QStringLiteral("选一个视频，点「确定」开始播放\n目录：%1（共 %2 个）").arg(videoDirPath).arg(videoFileInfos.size()),
            this);
    titleLabel->setStyleSheet(QStringLiteral("font-size: 30px; color: #E8A908;"));
    titleLabel->setWordWrap(true); // 太长时自动换行
    mainLayout->addWidget(titleLabel);

    // 第 3 步 文件列表。QListWidget 默认单选（SingleSelection）：点一行就选中它，之前选中的自动取消；
    //   文件多了超出高度会自动出现滚动条
    videoFileList = new QListWidget(this);
    for (const QFileInfo &videoFileInfo : videoFileInfos) {
        // 一行显示文件名和大小；完整路径用 setData(Qt::UserRole, 值) 存在这一行上，getSelectedFilePath 再取回来。
        // Qt::UserRole：Qt 留给程序自己存数据的位置，不会显示出来
        const double fileSizeMegabytes = static_cast<double>(videoFileInfo.size()) / 1024.0 / 1024.0;
        auto *videoFileItem = new QListWidgetItem(
                QStringLiteral("%1    （%2 MB）").arg(videoFileInfo.fileName()).arg(fileSizeMegabytes, 0, 'f', 1),
                videoFileList); // 传列表当父对象：new 出来就加进列表，列表析构时一起 delete
        videoFileItem->setData(Qt::UserRole, videoFileInfo.absoluteFilePath());
        if (videoFileInfo.absoluteFilePath() == QFileInfo(currentFilePath).absoluteFilePath()) {
            videoFileList->setCurrentItem(videoFileItem); // 默认选中正在播的那个
        }
    }
    mainLayout->addWidget(videoFileList, 1); // 伸展系数 1：多出来的高度都给列表

    // 第 4 步 确定 / 取消。accept() / reject()：关掉弹窗，让 exec() 分别返回 Accepted / Rejected
    auto *okButton = new QPushButton(QStringLiteral("确定"), this);
    auto *cancelButton = new QPushButton(QStringLiteral("取消"), this);
    okButton->setEnabled(!videoFileInfos.isEmpty()); // 目录里没有视频：确定点不了，只能取消
    connect(okButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(cancelButton);
    buttonLayout->addWidget(okButton);
    mainLayout->addLayout(buttonLayout);

    // 竖屏 1080×1920：宽度和「内存配置」弹窗一样，高度够放 6、7 行
    resize(980, 1000);
}

/**
 * @brief 选中的文件
 * @return 完整路径；没选中时为空
 * @note currentItem()：当前选中的那一行，一行都没有时是 nullptr
 */
QString VideoFileDialog::getSelectedFilePath() const {
    const QListWidgetItem *selectedItem = videoFileList->currentItem();
    if (selectedItem == nullptr) {
        return QString();
    }
    return selectedItem->data(Qt::UserRole).toString();
}
