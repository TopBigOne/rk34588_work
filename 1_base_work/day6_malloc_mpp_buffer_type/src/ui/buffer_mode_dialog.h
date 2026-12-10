#pragma once

#include <QButtonGroup>
#include <QDialog>

#include "video/frame_buffer_mode/frame_buffer_mode.h"

/**
 * @brief 弹窗：列出解码器输出图像内存的 4 种配置，每种一个单选按钮加一段说明，选好点「确定」
 * @note 板子是竖屏触摸屏，字和按钮都做大。用法：
 *       BufferModeDialog dialog(当前配置, 父窗口); if (dialog.exec() == QDialog::Accepted) { dialog.getSelectedModeKind(); }
 */
class BufferModeDialog : public QDialog {
    Q_OBJECT

public:
    /**
     * @brief 构造：建 4 个选项，选中当前配置
     * @param[in] currentModeKind  现在用的配置，打开时默认选中它
     * @param[in] parent       父窗口；弹窗显示在它上面
     * @note 不在构造里 exec，由调用方决定什么时候弹出来
     */
    explicit BufferModeDialog(FrameBufferModeKind currentModeKind, QWidget *parent = nullptr);

    /**
     * @brief 用户选中的配置
     * @return 配置
     * @note exec() 返回 Accepted 以后再读才有意义
     */
    FrameBufferModeKind getSelectedModeKind() const;

private:
    QButtonGroup *modeButtonGroup; // 4 个单选按钮放在一组里，同一时间只能选中一个；按钮的 id 就是 kAllFrameBufferModeKinds 的下标
};
