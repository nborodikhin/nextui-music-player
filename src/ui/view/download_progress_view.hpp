#ifndef __UI_VIEW_DOWNLOAD_PROGRESS_VIEW_HPP__
#define __UI_VIEW_DOWNLOAD_PROGRESS_VIEW_HPP__

#include "ui/view/progress_bar_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui/view/ui_view.hpp"

/** The progress of a running download: a progress track, the percent, the speed and the time left. */
class DownloadProgressView final : public UiView {
public:
    DownloadProgressView();

    /** Pass 0 or less in `etaSec` to show no time left. */
    void setProgress(int percent, int speedBps, int etaSec);
    void setSelected(bool selected);

    void layout(UiLayoutContext& context) override;

private:
    ProgressTrackView track;
    TextView infoText;
};

#endif
