#pragma once

#include <QDialog>
#include <QListWidget>
#include <QString>

/**
 * @brief 弹窗：列出某个目录下的所有视频文件，点一个选中，点「确定」播放它，点「取消」关掉弹窗
 * @note 板子是竖屏触摸屏，字和每一行都做大。用法：
 *       VideoFileDialog dialog(正在播的文件路径, 父窗口);
 *       if (dialog.exec() == QDialog::Accepted) { dialog.getSelectedFilePath(); }
 */
class VideoFileDialog : public QDialog {
    Q_OBJECT

public:
    /**
     * @brief 构造：列出 currentFilePath 所在目录下的视频文件，选中正在播的那个
     * @param[in] currentFilePath  正在播的文件路径（例如 /data/av/jar/jar_1.mp4）；列的是它所在的目录
     * @param[in] parent           父窗口；弹窗显示在它上面
     * @note 不在构造里 exec，由调用方决定什么时候弹出来
     */
    explicit VideoFileDialog(const QString &currentFilePath, QWidget *parent = nullptr);

    /**
     * @brief 用户选中的文件
     * @return 完整路径；一个都没选中时返回空字符串
     * @note exec() 返回 Accepted 以后再读才有意义
     */
    QString getSelectedFilePath() const;

private:
    QListWidget *videoFileList; // 每行一个文件名；完整路径存在这一行的 Qt::UserRole 数据里
};
