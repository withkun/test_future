#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include "ui/layer_manager.h"
#include "ui/roi.h"
#include "ui/roi/roi_fullimage.h"
#include "utils/log.h"
#include "utils/qt_utils.h"
#include "promise-cpp/add_ons/qt/promise_qt.hpp"
#include "utils/event_holder.h"
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QKeyEvent>
#include <QStyleOption>


static void roiInitTable(RoiFullImage *roi) {
    roi->cfgTable_->push_back({ "zoom", &roi->zoom_ });
    roi->cfgTable_->push_back({ "zoomCenter", &roi->zoomCenter_ });
}

RoiFullImage::RoiFullImage()
    : Roi("full_image", Roi::kInternal) {
    roiInitTable(this);
    this->zoom_ = 1;
    this->zoomCenter_ = cv::Point2f{ 0.5f, 0.5f };
}

RoiFullImage::RoiFullImage(const RoiFullImage &right)
    : Roi(right) {
    roiInitTable(this);
    this->zoom_ = right.zoom_;
    this->zoomCenter_ = right.zoomCenter_;
}

cv::RotatedRect RoiFullImage::minAreaRect() const {
    return cv::RotatedRect();
}

// 获取roi区域的图像（超出图像范围的部分，使用patchBgra填充）
std::pair<cv::Mat, cv::RotatedRect> RoiFullImage::roiImage(const cv::Mat &inputImage, const cv::Scalar &patchBgra, bool tryInPlace, bool isMarginTransparent) const {
    return Roi::roiImage(inputImage, patchBgra, tryInPlace, isMarginTransparent);
}

// 获取姿态
Attitude RoiFullImage::getAttitude() const {
    Attitude ret;
    ret.score_ = 0;
    ret.radian_ = 0;
    return ret;
}

bool RoiFullImage::contains(const cv::Point2f &) const {
    return true;
}

class UiRoiFullImage::Impl {
public:
    Impl(UiRoiFullImage *thiz) : thiz_(thiz) {}
    UiRoiFullImage *thiz_;
    std::shared_ptr<RoiFullImage>     data_;        // 数据对象
    std::shared_ptr<QPointF>          selectStart_; // 选择开始位置（相对于父窗口的位置）
    QPointF                           selectEnd_;   // 选择结束位置（相对于父窗口的位置）
    EventHolder                       eventHolder_; // 数据绑定句柄
    EventHolder                       eventHolder2_; // 事件句柄

    void showPosition(const cv::Point2f *pos);
    promise::Promise runMenuLayerTool(std::shared_ptr<UiLayerTool> uiLayerTool, const QPoint &pos);  // 层工具的菜单
    promise::Promise runMenu(const QPoint &pos);  // 默认的菜单
};

UiRoiFullImage::UiRoiFullImage(const std::shared_ptr<Roi> &roi)
    : UiRoi(roi)
    , impl_(new Impl(this)) {
    impl_->selectStart_ = nullptr; // 初始移动起点
    impl_->selectEnd_ = QPointF(0, 0);

    impl_->data_ = std::dynamic_pointer_cast<RoiFullImage>(data_);
    //impl_->eventHolder_ += bindDataToObject(&zoom_, &zoom);
    //impl_->eventHolder_ += bindDataToObject(&zoomCenter_, &zoomCenter);

    impl_->eventHolder_ += impl_->data_->zoom_.onChanged([=] {
        std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
        if (layerManager) {
            ImageController *imageController = layerManager->imageController();
            if (imageController) {
                emit imageController->imageHover(QPointF(0, 0), false);
            }
        }
    });
}

UiRoiFullImage::~UiRoiFullImage() {
    impl_->eventHolder_.clear();
}


void UiRoiFullImage::paint(QPainter &qp, bool isDrawHotSpot) {
    if (impl_->data_ && impl_->data_->isInitialized_)
        impl_->data_->paint(*this, qp, true, (isDrawHotSpot && !impl_->selectStart_));
}

void RoiFullImage::paint(UiRoi &uiRoi_, QPainter &qp, bool isFirstInGroup, bool isDrawHotSpot) {
    (void)isFirstInGroup;
    (void)isDrawHotSpot;

    UiRoiFullImage &uiRoi = static_cast<UiRoiFullImage &>(uiRoi_);
    // 仅处于移动动态中才画
    if (!uiRoi.impl_->selectStart_) return;

    double x = std::min(uiRoi.impl_->selectStart_->x(), uiRoi.impl_->selectEnd_.x());
    double y = std::min(uiRoi.impl_->selectStart_->y(), uiRoi.impl_->selectEnd_.y());
    double rx = std::max(uiRoi.impl_->selectStart_->x(), uiRoi.impl_->selectEnd_.x());
    double ry = std::max(uiRoi.impl_->selectStart_->y(), uiRoi.impl_->selectEnd_.y());

    qp.setRenderHints(QPainter::Antialiasing);
#if 1
    qp.save();

    // 画矩形
    qreal lineWidth = ROI_LINE_WIDTH;
#define ROI_FOCUS_COLOR   QColor(255, 60, 25, 230)
#define ROI_UNFOCUS_COLOR QColor(200, 80, 25, 230)
    QColor color = uiRoi.widget()->hasFocus() ? ROI_FOCUS_COLOR : ROI_UNFOCUS_COLOR;
    //QBrush brush(color);
    //brush.setStyle(Qt::BrushStyle::SolidPattern);
    QPen pen(color, lineWidth);
    pen.setStyle(Qt::PenStyle::DotLine);
    pen.setCapStyle(Qt::PenCapStyle::RoundCap);
    pen.setJoinStyle(Qt::PenJoinStyle::RoundJoin);
    qp.setPen(pen);
    QRectF rect = { x, y, rx - x, ry - y  };
    qp.drawRect(rect);

    qp.restore();
#endif
}

bool RoiFullImage::equals(const Roi& other) const {
    RoiFullImage* otherFullImage = dynamic_cast<RoiFullImage*>(const_cast<Roi*>(&other));
    if (otherFullImage == nullptr) {
        return false;
    }

    return this->zoom_ == otherFullImage->zoom_ && this->zoomCenter_ == otherFullImage->zoomCenter_;
}

promise::Promise UiRoiFullImage::runMoving(const QPointF &startPos) {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();

    QSizeF imageOriginalSize = imageSize();
    QSizeF windowSize = this->widget()->size();
    QPointF oldImageZoomCenter = imageZoomCenter();
    double oldZoom = imageZoom();
    // 计算在旧的图像中的位置
    auto oldWidgetToImage = [=](const QPointF &pos) {
        QRectF fullViewRect;     // 图像全图区域：相对于窗口显示的位置和大小
        ::getZoomRect(imageOriginalSize,
            windowSize,
            oldImageZoomCenter,
            oldZoom,
            nullptr,
            nullptr,
            &fullViewRect);

        const QPointF &imagePos = ::widgetToImage(fullViewRect, imageOriginalSize, pos);
        return imagePos;
    };

    const QPointF &imageStartPos = oldWidgetToImage(startPos);
    //QPointF startZoomCenter = imageZoomCenter();

    // 移动状态
    layerManager->setFocusedLayerTool(this);
    return promise::doWhile(PM_LOC, [=](promise::DeferLoop loop) {
        // 抓住鼠标
        this->widget()->grabMouse(Qt::SizeAllCursor);

        // 鼠标移动，移动本组件
        auto waitMouseMove = layerManager->waitEvent(this, QEvent::MouseMove).then(PM_LOC, [=](QEvent *event) {
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return loop.doContinue(PM_LOC); // will goto doWhile

            const QPointF &pos = mouseEvent->pos();
            const QPointF &imagePos = oldWidgetToImage(pos);

            LOG_DEBUG("Move from {} => {}\n", startPos, pos);
            LOG_DEBUG("Move from {} => {}\n", imageStartPos, imagePos);
            LOG_DEBUG("Move from {} => {}\n", imageZoom(), imageZoomCenter());

            const QPointF &zoomStartPos = imageToZoom(imageStartPos, imageOriginalSize);
            const QPointF &zoomEndPos = imageToZoom(imagePos, imageOriginalSize);

            // 新的中心位置
            QPointF zoomCenter(
                oldImageZoomCenter.x() - (zoomEndPos.x() - zoomStartPos.x()),
                oldImageZoomCenter.y() - (zoomEndPos.y() - zoomStartPos.y())
            );
            // 调整中心点以避免缩放或移动出界
            //zoomCenter_ = adjustZoomCenter(zoomCenter, zoom_);
            if(imageOriginalSize != QSizeF(0, 0))
                impl_->data_->zoomCenter_ = qt2cv(zoomCenter);

            this->update();

            return loop.doContinue(PM_LOC);
        });

        // 鼠标松开
        auto waitMouseButtonRelease = layerManager->waitEvent(this, QEvent::MouseButtonRelease).then(PM_LOC, [=](QEvent *event) {
            PTD;
            return loop.doBreak(PM_LOC);
        });

        // 两个事件只处理其中任一个
        raceAndReject2nd(loop, { waitMouseMove, waitMouseButtonRelease });
    }).finally(PM_LOC, [=]() {
        layerManager->setFocusedLayerTool(nullptr);
        this->widget()->releaseMouse();
    });
}


static void getCursorShape(
    const VMap<std::shared_ptr<UiLayerTool>> &layerTools,
    const QPointF &pos,
    Qt::CursorShape &cursorShape,
    std::shared_ptr<UiLayerTool> &uiLayerTool) {
#if 0
    // 判断是否在roi区域之内
    for (auto roi : rois) {
        if (std::dynamic_pointer_cast<UiRoiFullImage>(roi))
            continue;

        bool inRoi = roi->getArea()->contains(pos);
        if (inRoi) {
            LOG_INFO("in {} {}", roi, roi->getArea()->roiType_);
        }
    }
#endif

    cursorShape = Qt::ArrowCursor;
    uiLayerTool = nullptr;

    // 判断是否在roi边界和关键点之上
    for (const auto &item : layerTools) {
        auto layerTool = item.second;
        if (std::dynamic_pointer_cast<UiRoiFullImage>(layerTool)) {
            continue;
        }

        if (const std::shared_ptr<UiRoi> &uiRoi = std::dynamic_pointer_cast<UiRoi>(layerTool); uiRoi) {
            Qt::CursorShape mouseDirection;
            if (uiRoi->isOnObject(pos, mouseDirection)) {
                if (!uiRoi->data_->isRef_
                    && !uiRoi->isReadonly_) {
                    cursorShape = mouseDirection;
                }
                else if (mouseDirection != Qt::IBeamCursor) {
                    // Qt::IBeamCursor：去除文本区域
                    cursorShape = Qt::PointingHandCursor; // Qt::PointingHandCursor作为特殊的“复制品”指示，不要给正常ROI用
                }

                if (cursorShape != Qt::ArrowCursor) {
                    uiLayerTool = uiRoi;
                    return;
                }
            }
        }

        if (const std::shared_ptr<UiOsd> &uiOsd = std::dynamic_pointer_cast<UiOsd>(layerTool); uiOsd) {
            Qt::CursorShape mouseDirection;
            if (uiOsd->isOnObject(pos, mouseDirection)) {
                cursorShape = mouseDirection;
                uiLayerTool = uiOsd;
                return;
            }
        }
    }


    // 判断其余的姿态
    for (const auto &item : layerTools) {
        auto layerTool = item.second;
        if (std::dynamic_pointer_cast<UiRoiFullImage>(layerTool)) {
            continue;
        }

        const std::shared_ptr<UiRoi> &uiRoi = std::dynamic_pointer_cast<UiRoi>(layerTool);
        if (!uiRoi) continue;
        auto widget = uiRoi->getData()->widget_.lock();
        if (!widget) continue;
        const Widget::RefAttitudes &attitudes = widget->getAttitudes();
        if (attitudes.hasRefVar_) {
            for (size_t i = 1; i < attitudes.attitudes_.size(); ++i) {
                const std::shared_ptr<Attitude> &attitude0 = attitudes.attitudes_.front();
                const std::shared_ptr<Attitude> &attitude1 = attitudes.attitudes_[i];

                const cv::Point2f &pos0 = cvAddAttitude(cvRemoveAttitude(qt2cv(pos), *attitude1), *attitude0);
                Qt::CursorShape mouseDirection;
                if (uiRoi->isOnObject(cv2qt(pos0), mouseDirection)) {
                    cursorShape = Qt::PointingHandCursor; // Qt::PointingHandCursor作为特殊的“复制品”指示，不要给正常ROI用
                    uiLayerTool = uiRoi;
                    return;
                }
            }
        }
    }
}


promise::Promise UiRoiFullImage::runMove() {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    this->widget()->setCursor(Qt::ArrowCursor);
    impl_->data_->isInitialized_ = true;
    impl_->selectStart_ = nullptr;

    // 设定移动中的顶点

    auto runMoveOne = [=] {
        ImageController *imageController = layerManager->imageController();
        return layerManager->listenEvents(PM_LOC, this,
            // 鼠标移动，根据位置设置鼠标形状
            QEvent::HoverMove,
            QEvent::MouseMove,
            [=](QEvent *event, const promise::Defer &defer) {
                PTD;
                // 设定移动中的顶点
                QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
                const QPointF &pos = widgetToImage(mouseEvent->pos());
                if (qIsFinite(pos)) {
                    emit imageController->imageHover(pos, true);
                }

                Qt::CursorShape cursorShape;
                std::shared_ptr<UiLayerTool> uiLayerTool;
                getCursorShape(layerManager->layerTools(), pos, cursorShape, uiLayerTool);
                this->widget()->setCursor(cursorShape);
                //this->update();
            },

            // 鼠标点击，根据位置判断进入其他状态
            QEvent::MouseButtonPress,
            [=](QEvent *event, const promise::Defer &defer) {
                PTD;
                QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
                if (!mouseEvent) return;

                const QPointF &pos = widgetToImage(mouseEvent->pos());
                if (qIsFinite(pos)) {
                    emit imageController->imageHover(pos, true);
                }

                if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                    PTD;

                    // 开始移动
                    runMoving(mouseEvent->pos()).then(PM_LOC, defer);

                    Qt::CursorShape cursorShape;
                    std::shared_ptr<UiLayerTool> uiLayerTool;
                    getCursorShape(layerManager->layerTools(), pos, cursorShape, uiLayerTool);
                    if (uiLayerTool && uiLayerTool.get() != this) {
                        // 借用下通知移动，只是让其显示ROI信息区域
                        layerManager->notifyMove(uiLayerTool.get());
                    }
                }

                if (mouseEvent->buttons().testFlag(Qt::RightButton)) {
                    PTD;
                    Qt::CursorShape cursorShape;
                    std::shared_ptr<UiLayerTool> uiLayerTool;
                    getCursorShape(layerManager->layerTools(), pos, cursorShape, uiLayerTool);
                    if (uiLayerTool != nullptr && cursorShape == Qt::PointingHandCursor) {
                        impl_->runMenuLayerTool(uiLayerTool, mouseEvent->pos()).then(PM_LOC, defer);
                    }
                    else if (uiLayerTool == nullptr) {
                        impl_->runMenu(mouseEvent->pos()).then(PM_LOC, defer);
                    }
                }
        });
    };


    // 等待左键点击
    return pendingTask_ = promise::doWhile(PM_LOC, [=](promise::DeferLoop loop) {
        runMoveOne().then(PM_LOC, loop);
    }).

    // 取消处理
    finally(PM_LOC, [=]() {
        // TODO
        PTD;
        //layerManager->remove(this);
        pendingTask_.clear();
    });
}



promise::Promise UiRoiFullImage::runSelectingImageArea(const QPointF &startPos) {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();

    //QSizeF imageOriginalSize = imageSize();
    //QSizeF windowSize = this->widget()->size();
    //QPointF oldImageZoomCenter = imageZoomCenter();
    //double oldZoom = imageZoom();
    // 计算在旧的图像中的位置
    //auto oldWidgetToImage = [=](const QPointF &pos) {
    //    QRectF fullViewRect;     // 图像全图区域：相对于窗口显示的位置和大小
    //    ::getZoomRect(imageOriginalSize,
    //        windowSize,
    //        oldImageZoomCenter,
    //        oldZoom,
    //        nullptr,
    //        nullptr,
    //        &fullViewRect);

    //    const QPointF &imagePos = ::widgetToImage(fullViewRect, imageOriginalSize, pos);
    //    return imagePos;
    //};

    //const QPointF &imageStartPos = oldWidgetToImage(startPos);
    //QPointF startZoomCenter = imageZoomCenter();

    // 移动状态
    return promise::doWhile(PM_LOC, [=](promise::DeferLoop loop) {
        // 抓住鼠标
        this->widget()->grabMouse(Qt::SizeBDiagCursor);

        // 鼠标移动，移动本组件
        auto waitMouseMove = layerManager->waitEvent(this, QEvent::MouseMove).then(PM_LOC, [=](QEvent *event) {
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return loop.doContinue(PM_LOC); // will goto doWhile

            const QPointF &pos = mouseEvent->pos();
            this->impl_->selectEnd_ = pos;

            this->update();

            return loop.doContinue(PM_LOC);
        });

        // 鼠标松开
        auto waitMouseButtonRelease = layerManager->waitEvent(this, QEvent::MouseButtonRelease).then(PM_LOC, [=](QEvent *event) {
            PTD;
            return loop.doBreak(PM_LOC);
        });

        // 两个事件只处理其中任一个
        raceAndReject2nd(loop, { waitMouseMove, waitMouseButtonRelease });
    }).finally(PM_LOC, [=]() {
        this->widget()->releaseMouse();
    });
}


promise::Promise UiRoiFullImage::runSelectImageArea() {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    this->widget()->setCursor(Qt::CrossCursor);
    impl_->selectStart_ = nullptr;

    if (pendingTask_)
        pendingTask_.reject(PM_LOC);

    // 等待左键点击
    layerManager->setFocusedLayerTool(this);
    return pendingTask_ = promise::doWhile(PM_LOC, [=](promise::DeferLoop loop) {
        PTD;
        // 鼠标移动，根据位置设置鼠标形状
        auto onMoving = [=](QEvent *event) {
            PTD;
            // 设定移动中的顶点
            this->widget()->setCursor(Qt::CrossCursor);
            return loop.doContinue(PM_LOC); // will goto doWhile
        };
        auto waitHoverMove = layerManager->waitEvent(this, QEvent::HoverMove).then(PM_LOC, onMoving);
        auto waitMouseMove = layerManager->waitEvent(this, QEvent::MouseMove).then(PM_LOC, onMoving);

        auto waitMouseButtonPress = layerManager->waitEvent(this, QEvent::MouseButtonPress).then(PM_LOC, [=](QEvent *event) {
            PTD;
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return loop.doContinue(PM_LOC); // will goto doWhile

            if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                PTD;
                // 开始移动
                impl_->selectStart_ = std::make_shared<QPointF>(mouseEvent->pos());
                impl_->selectEnd_ = (*impl_->selectStart_);
                this->widget()->setCursor(Qt::SizeFDiagCursor);
                this->update();
                return loop.doBreak(PM_LOC, mouseEvent);
            }
            else
                return loop.doContinue(PM_LOC);
        });

        // 以上几个事件只处理其中任一个
        raceAndReject2nd(loop, { waitHoverMove, waitMouseMove, waitMouseButtonPress });
    }).

    then(PM_LOC, [=](QMouseEvent *mouseEvent) {
        layerManager->setFocusedLayerTool(this);
        return runSelectingImageArea(mouseEvent->pos());
    }).

    finally(PM_LOC, [=]() {
        layerManager->setFocusedLayerTool(nullptr);
    }).

    // 转到移动状态
    then(PM_LOC, [=]() {
        // 设定父窗口的 zoom_ 和 zoomCenter_ 属性
        double x = std::min(impl_->selectStart_->x(), impl_->selectEnd_.x());
        double y = std::min(impl_->selectStart_->y(), impl_->selectEnd_.y());
        double rx = std::max(impl_->selectStart_->x(), impl_->selectEnd_.x());
        double ry = std::max(impl_->selectStart_->y(), impl_->selectEnd_.y());
        impl_->selectStart_ = nullptr;

        QPointF pos{ x, y };
        QSizeF size{ rx - x, ry - y };
        QRectF rect{ pos, size };
        QRectF imageRect = widgetToImage(rect);
        if (imageRect.width() < ZOOM_MIN_PIXEL)
            imageRect.setWidth(ZOOM_MIN_PIXEL);
        if (imageRect.height() < ZOOM_MIN_PIXEL)
            imageRect.setHeight(ZOOM_MIN_PIXEL);

        //x = imageRect.x();
        //rx = imageRect.right();
        //y = imageRect.y();
        //ry = imageRect.bottom();

        QSizeF imageOriginalSize = imageSize();
        //if (x < 0) x = 0;
        //if (rx > imageOriginalSize.width()) rx = imageOriginalSize.width();
        //if (y < 0) y = 0;
        //if (ry > imageOriginalSize.height()) ry = imageOriginalSize.height();

        double zoom = std::min(imageOriginalSize.width() / imageRect.width(),
                               imageOriginalSize.height() / imageRect.height());
        QPointF zoomCenter = { imageRect.center().x() / imageOriginalSize.width(),
                               imageRect.center().y() / imageOriginalSize.height() };

#define MIN_ZOOM_SIZE 10
        if (zoom * imageOriginalSize.width() > MIN_ZOOM_SIZE
            && zoom * imageOriginalSize.height() > MIN_ZOOM_SIZE
            && zoomCenter.x() >= 0 && zoomCenter.x() < 1
            && zoomCenter.y() >= 0 && zoomCenter.y() < 1) {
            impl_->data_->zoom_ = zoom;
            impl_->data_->zoomCenter_ = qt2cv(zoomCenter);

            this->update();
        }

        LOG_INFO("imageRect = {}, imageSize = {}", imageRect, imageOriginalSize);

        return runMove();
    }).

    // 取消处理
    finally(PM_LOC, [=]() {
        // TODO
        PTD;
        //layerManager->remove(this);
        pendingTask_.clear();
    });
}


promise::Promise UiRoiFullImage::Impl::runMenuLayerTool(std::shared_ptr<UiLayerTool> uiLayerTool, const QPoint &pos) {

    return promise::delay(0).then(PM_LOC, [=] {

        //std::shared_ptr<LayerManager> layerManager = thiz_->layerManager_.lock();
        QMenu *menu = new QMenu(thiz_->widget());
        menu->setLayoutDirection(Qt::LeftToRight);
        std::shared_ptr<std::vector<std::function<promise::Promise()>>> getPromises = std::make_shared<std::vector<std::function<promise::Promise()>>>();

        auto ret = promise::newPromise(PM_LOC, [=](promise::Defer defer) {

            FnAddMenu addMenu = [=](QAction *action, const std::function<promise::Promise()> &getPromise) {
                // 编辑菜单处理
                int index = (int)getPromises->size();
                getPromises->push_back(getPromise);
                connect(action, &QAction::triggered, [=]() {
                    defer.resolve(PM_LOC, index);
                });
            };

            auto colorNames = uiLayerTool->getColorNames();
            if (colorNames.size() == 0) {
                colorNames.emplace_back("", 0);
            }

            for (const auto &item : colorNames) {
                QString colorName = QString::fromStdString(item.first);
                int colorIndex = item.second;

                if (!colorName.isEmpty())
                    colorName = ": " + colorName;

                // 修改颜色
                QAction *actionSetColor = menu->addAction(QIcon(QPixmap(":/icons/color.png")), tr("Set color") + colorName);
                actionSetColor->setObjectName("actionSetColor");
                addMenu(actionSetColor, [=] {
                    // 进入颜色选择模式
                    return uiLayerTool->runSetColor(pos, colorIndex);
                });

                // 修改颜色
                QAction *actionSetAutoColor = menu->addAction(QIcon(QPixmap(":/icons/color.png")), tr("Auto allocate color") + colorName);
                actionSetAutoColor->setObjectName("actionSetAutoColor");
                addMenu(actionSetAutoColor, [=] {
                    // 设置自动分配颜色
                    uiLayerTool->setAutoColor(colorIndex);
                    return promise::resolve(PM_LOC);
                });
            }

            // 显示隐藏区域信息窗口
            QAction *actionToggleLayerInfo = menu->addAction(QIcon(QPixmap(":/icons/layer_info.png")), QObject::tr("show / hide layer information window"));
            actionToggleLayerInfo->setObjectName("actionToggleLayerInfo");
            addMenu(actionToggleLayerInfo, [=] {
                std::shared_ptr<LayerManager> layerManager = thiz_->layerManager_.lock();
                if (layerManager) {
                    ImageController *imageController = layerManager->imageController();
                    if (imageController) {
                        QToolButton *layerInfoButton = imageController->findChild<QToolButton *>("layerInfoButton");
                        if (layerInfoButton) {
                            layerInfoButton->toggle();
                            emit layerManager->moveLayer(uiLayerTool.get());
                        }
                    }
                }
                return promise::resolve(PM_LOC);
            });

            // 其他
            auto waitMenuHide = promise::waitEvent(menu, QEvent::Hide).then(PM_LOC, [=]() {
                return promise::yield().then(PM_LOC, [=]() {
                    defer.resolve(PM_LOC, (int)-1);
                });
            });
            raceAndReject(PM_LOC, defer.getPromise(), waitMenuHide);

        }).then(PM_LOC, [=](int index) {
            if (index >= 0 && index < getPromises->size()) {
                return (*getPromises)[index]();
            }
            else {
                PTD;
                return promise::resolve(PM_LOC);
            }
        }).always(PM_LOC, [=]() {
            return thiz_->runWorkaroundMaskCursor(Qt::ArrowCursor);
        });

        menu->exec(QCursor::pos());
        menu->deleteLater();

        return ret;

    });
}


promise::Promise UiRoiFullImage::Impl::runMenu(const QPoint &pos) {

    return promise::delay(0).then(PM_LOC, [=] {
        VList<std::shared_ptr<Roi>> rois0;
        std::weak_ptr<Widget> wWidget;
        std::map<std::weak_ptr<Roi>, QColor> oldColors;

        std::shared_ptr<LayerManager> layerManager = thiz_->layerManager_.lock();
        ImageController *imageController = layerManager->imageController();
        if (imageController) {
            auto widget = imageController->getWidget();
            wWidget = widget;
            if (widget) {
                auto lock = hi_shared_lock(widget->rois0_);
                rois0 = widget->rois0_;
            }
        }

        if (rois0.size() == 0) {
            // 没有要显示的菜单
            return promise::resolve(PM_LOC);
        }

        // 保存原来的颜色
        for (const std::shared_ptr<Roi> &roi0 : rois0) {
            oldColors[roi0] = roi0->color_;
        }
        auto restoreColor = [=](bool useUpdate) {
            bool isChanged = false;
            auto widget = wWidget.lock();
            for (const auto &item : oldColors) {
                auto roi0 = item.first.lock();
                const QColor &color = item.second;
                if (roi0 && roi0->color_ != color) {
                    roi0->color_ = color;
                    isChanged = true;
                }
            }
            if(isChanged && widget && useUpdate)
                widget->updateRois(Widget::kFromConfigRois0);
            return isChanged;
        };

        QMenu *menu = new QMenu(thiz_->widget());
        menu->setLayoutDirection(Qt::LeftToRight);
        std::shared_ptr<std::vector<std::function<promise::Promise()>>> getPromises = std::make_shared<std::vector<std::function<promise::Promise()>>>();

        auto ret = promise::newPromise(PM_LOC, [=](promise::Defer defer) {

            auto addMenu = [=](QAction *action, std::weak_ptr<Roi> wRoi0, const std::function<promise::Promise()> &getPromise) {
                if (action) {
                    // 编辑菜单处理
                    int index = (int)getPromises->size();
                    getPromises->push_back(getPromise);
                    connect(action, &QAction::triggered, [=] {
                        defer.resolve(PM_LOC, index);
                    });
                    connect(action, &QAction::hovered, [=] {
                        auto roi0 = wRoi0.lock();
                        auto widget = wWidget.lock();
                        bool isChanged = restoreColor(false);
                        if (roi0) {
                            roi0->color_ = QColor(Qt::red);
                            isChanged = true;
                        }

                        if (isChanged && widget)
                            widget->updateRois(Widget::kFromConfigRois0);
                    });
                }
            };


            if (rois0.size() > 0) {
                QMenu *menuRois = menu->addMenu(QIcon(QPixmap(":/icons/remove.png")), QObject::tr("Remove the ROI"));
                menuRois->setObjectName("actionRemove");
                for (const std::shared_ptr<Roi> &roi0 : rois0) {
                    // 删除菜单处理
                    const RoiFactory *roiFactory = UiRoi::getRoiFactory(roi0->roiType_);
                    QAction *actionRemove = nullptr;
                    if (roiFactory != nullptr) {
                        actionRemove = menuRois->addAction(QIcon(QPixmap(roiFactory->iconFile_)),
                                                           QObject::tr("%1: %2")
                                                                .arg(roiFactory->name_)
                                                                .arg(QString::fromStdString(roi0->text_)));
                    }
                    else {
                        actionRemove = menuRois->addAction(QIcon(QPixmap(":/icons/remove.png")),
                                                           QObject::tr("Unknown ROI type: %1")
                                                                .arg(QString::fromStdString(roi0->text_)));
                    }

                    std::weak_ptr<Roi> wRoi0 = roi0;
                    addMenu(actionRemove, wRoi0, [=] {
                        return promise::newPromise(PM_LOC, [=](promise::Defer defer) {
                            auto widget = wWidget.lock();
                            auto roi0 = wRoi0.lock();
                            if (widget && roi0) {
                                int res = 0;
                                if (widget->hasEmptyAttitudes()) {
                                    res = QMessageBox::question(imageController, "",
                                                                tr("Reference attitude variable was selected, but the set is empty.\n"
                                                                   "You may not see the ROI even which is configured here!\n\n"
                                                                   "Continue to remove the ROI (%1) anyway ?")
                                                                .arg(QString::fromStdString(roi0->text_)));
                                }
                                else {
                                    res = QMessageBox::question(imageController, "", tr("Remove the ROI (%1)?")
                                                                .arg(QString::fromStdString(roi0->text_)));
                                }

                                if (res == QMessageBox::Yes) {
                                    auto onScopeExit = layerManager->layerTools().scopedTriggerSource(Widget::kFromConfigRois0);
                                    //layerManager->remove(this);
                                    widget->rois0_.remove(roi0);
                                    widget->updateRois(Widget::kFromConfigRois0);
                                }
                            }
                            defer.resolve(PM_LOC);
                        });
                    });
                }
            }

            // 其他
            auto waitMenuHide = promise::waitEvent(menu, QEvent::Hide).then(PM_LOC, [=]() {
                return promise::yield().then(PM_LOC, [=]() {
                    defer.resolve(PM_LOC, (int)-1);
                });
            });
            raceAndReject(PM_LOC, defer.getPromise(), waitMenuHide);

        }).then(PM_LOC, [=](int index) {
            if (index >= 0 && index < getPromises->size()) {
                return (*getPromises)[index]();
            }
            else {
                PTD;
                return promise::resolve(PM_LOC);
            }
        }).always(PM_LOC, [=]() {
            restoreColor(true);
            return thiz_->runWorkaroundMaskCursor(Qt::ArrowCursor);
        });

        menu->exec(QCursor::pos());
        menu->deleteLater();

        return ret;

    });
}


void UiRoiFullImage::initialize() {
    auto layerManger = layerManager_.lock();
    if (layerManger) {
        ImageController *imageController = layerManger->imageController();
        if (imageController) {
            impl_->eventHolder2_.clear();
            impl_->eventHolder2_ += connect(imageController, &ImageController::imageHover, [=](const QPointF &pos, bool isOn) {
                if (isOn) {
                    const cv::Point2f &cvPos = qt2cv(pos);
                    impl_->showPosition(&cvPos);
                }
                else {
                    impl_->showPosition(nullptr);
                }

            });
        }
    }
}

promise::Promise UiRoiFullImage::runInitialize() {
    return promise::newPromise(PM_LOC);
}

promise::Promise UiRoiFullImage::runEdit() {
    return promise::newPromise(PM_LOC);
}


// 调整中心点以避免缩放或移动出界
QPointF UiRoiFullImage::adjustZoomCenter(const QPointF &center, double zoom) {
    // 防止x移出边界
    double zoomHalfSize = 0.5 / zoom;
    QPointF zoomCenter = center;
    if (center.x() - zoomHalfSize < 0)
        zoomCenter.setX(zoomHalfSize);
    else if (zoomCenter.x() + zoomHalfSize > 1)
        zoomCenter.setX(1 - zoomHalfSize);
    // 防止y移出边界
    if (zoomCenter.y() - zoomHalfSize < 0)
        zoomCenter.setY(zoomHalfSize);
    else if (zoomCenter.y() + zoomHalfSize > 1)
        zoomCenter.setY(1 - zoomHalfSize);
    return zoomCenter;
}

bool UiRoiFullImage::isOnObject(const QPointF &pos, Qt::CursorShape &mouseDirection) {
    (void)pos; (void)mouseDirection;
    return true;
}

void UiRoiFullImage::Impl::showPosition(const cv::Point2f *pos) {

    auto getZoom = [=] {
        QSizeF imageOriginalSize = thiz_->imageSize();
        QSizeF windowSize = thiz_->widget()->size();
        QRectF fullViewRect;     // 图像全图区域：相对于窗口显示的位置和大小
        ::getZoomRect(imageOriginalSize,
            windowSize,
            cv2qt(this->data_->zoomCenter_),
            this->data_->zoom_,
            nullptr,
            nullptr,
            &fullViewRect);
        double zoom = (double)fullViewRect.width() / (double)imageOriginalSize.width() * 100;
        return fmt::format("{}={}%", tr("zoom"), (int)(zoom + 0.5));
    };


    auto getText = [=] {
        if (pos == nullptr)
            return getZoom();

        std::string text = fmt::format("{}={:.3f}", tr("pos"), *pos);

        std::shared_ptr<Image> image = thiz_->getImage();
        if (image) {
            cv::Mat mat = image->image_.get();
            if (!mat.empty()) {
                // 亚像素坐标转变整数坐标
                int x = (int)pos->x;
                int y = (int)pos->y;
                int w = mat.cols;
                int h = mat.rows;

                text += fmt::format(", {}=[{},{}]", tr("image"), w, h);
                text += ", " + getZoom();

                if (x >= 0
                    && x < w
                    && y >= 0
                    && y < h) {
                    cv::Point p{ x,y };

                    switch (mat.type()) {
                    case CV_8UC1: {
                        // 单通道图像，认为是8位灰度图
                        uint8_t gray = mat.at<uint8_t>({ x,y });
                        text += fmt::format(", {}= <font style='background-color:rgb({},{},{})'>&nbsp;&nbsp;&nbsp;&nbsp;</font> {}",
                            tr("gray"),
                            gray, gray, gray,
                            gray);
                        break;
                    }
                    case  CV_8UC3: {
                        // 3通道图像，认为是24位BGR
                        const cv::Vec3b &v = mat.at<cv::Vec3b>({ x,y });
                        uint8_t b = v[0];
                        uint8_t g = v[1];
                        uint8_t r = v[2];
                        text += fmt::format(", rgb= <font style='background-color:rgb({},{},{})'>&nbsp;&nbsp;&nbsp;&nbsp;</font> [{},{},{}]",
                            r, g, b,
                            r, g, b);
                        break;
                    }
                    case CV_8UC4: {
                        // 4通道图像，认为是32位BGRA
                        const cv::Vec4b &v = mat.at<cv::Vec4b>({ x,y });
                        uint8_t b = v[0];
                        uint8_t g = v[1];
                        uint8_t r = v[2];
                        uint8_t a = v[3];
                        text += fmt::format(", rgba= <font style='background-color:rgb({},{},{})'>&nbsp;&nbsp;&nbsp;&nbsp;</font> [{},{},{},{}]",
                            r, g, b,
                            r, g, b, a);
                        break;
                    }
                    }
                }
            }
        }

        return text;
    };

    std::string text = getText();
    thiz_->showStatusMessage(QString::fromStdString(text), 3000);
}
