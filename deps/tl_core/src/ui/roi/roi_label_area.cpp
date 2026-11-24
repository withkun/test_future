#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include "ui/layer_manager.h"
#include "ui/roi.h"
#include "ui/roi/roi_label_area.h"
#include "types/attitude.h"
#include "utils/log.h"
#include "utils/qt_utils.h"
#include "utils/cv_utils.h"
#include "utils/var_type.h"
#include "promise-cpp/add_ons/qt/promise_qt.hpp"
#include "utils/event_holder.h"
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QKeyEvent>
#include <QMenu>
#include <QStyleOption>
#include <QMessageBox>


AP_REGISTRATION{
    anypro::registration::class_<RoiLabelArea>()
        .base<Roi>()
        .property("radian", &RoiLabelArea::radian_)
        .property("center", &RoiLabelArea::center_)
        .property("size", &RoiLabelArea::size_);
}

class UiRoiLabelArea::Impl {
public:
    Impl(UiRoiLabelArea *thiz) : thiz_(thiz) {}
    UiRoiLabelArea *thiz_;
    std::shared_ptr<RoiLabelArea>     data_;               // 数据对象
    std::shared_ptr<QPointF>          movingStartPoint_;   // 初始移动起点
    std::shared_ptr<QRectF>           textRect_;           // 文本显示的位置
    EventHolder                       eventHolder_;        // 数据绑定句柄

    bool isOnHotSpot_rotate(const QPointF &pos) const;     // 落入旋转柄上
    bool isOnHotSpot_text(const QPointF &pos) const;       // 落入标签文字上
    bool isOnHotSpot_center(const QPointF &pos) const;     // 落入区域中心点
    bool isOnBorder(const QPointF &pos,
                    Qt::WindowFrameSection *edge,
                    Qt::CursorShape *mouseDirection) const;// 落入区域边框

    void showPosition();
};

// 矩形边的位置转成鼠标图标呈现的角度
static Qt::CursorShape radianToDirection(double radian) {
    radian = radianToNormalRadian(radian);
#if 0
    if (radian < M_PI / 8)
        return Qt::SizeHorCursor; // ↔
    else if (radian < M_PI * 3 / 8)
        return Qt::SizeFDiagCursor; // ⤡
    else if (radian < M_PI * 5 / 8)
        return Qt::SizeVerCursor; // ↕
    else if (radian < M_PI * 7 / 8)
        return Qt::SizeBDiagCursor; // ⤢
    else if (radian < M_PI * 9 / 8)
        return Qt::SizeHorCursor; // ↔
    else if (radian < M_PI * 11 / 8)
        return Qt::SizeFDiagCursor; // ⤡
    else if (radian < M_PI * 13 / 8)
        return Qt::SizeVerCursor; // ↕
    else if (radian < M_PI * 15 / 8)
        return Qt::SizeBDiagCursor; // ⤢
    else
        return Qt::SizeHorCursor; // ↔
#else
    if (radian < M_PI / 4)
        return Qt::SizeHorCursor; // ↔
    else if (radian < M_PI * 3 / 4)
        return Qt::SizeVerCursor; // ↕
    else if (radian < M_PI * 5 / 4)
        return Qt::SizeHorCursor; // ↔
    else if (radian < M_PI * 7 / 4)
        return Qt::SizeVerCursor; // ↕
    else
        return Qt::SizeHorCursor; // ↔
#endif
}

// 根据角度旋转后的鼠标箭头方向
static Qt::CursorShape getRotatedMouseDirection(double radian, const Qt::CursorShape &mouseDirection) {
    Qt::CursorShape ret = mouseDirection;
    bool swapHV = (radianToDirection(radian) != Qt::SizeHorCursor);
    if (swapHV) {
        if (ret == Qt::SizeFDiagCursor) ret = Qt::SizeBDiagCursor;
        else if (ret == Qt::SizeBDiagCursor) ret = Qt::SizeFDiagCursor;
        else if (ret == Qt::SizeHorCursor) ret = Qt::SizeVerCursor;
        else if (ret == Qt::SizeVerCursor) ret = Qt::SizeHorCursor;
    }
    return ret;
}

static void roiInitTable(RoiLabelArea *roi) {
    roi->cfgTable_->push_back({ "center", &roi->center_ });
    roi->cfgTable_->push_back({ "radian", &roi->radian_ });
    roi->cfgTable_->push_back({ "size",   &roi->size_ });
}


RoiLabelArea::RoiLabelArea()
    : Roi("label_area", Roi::kLabelArea) {
    // 默认大小和位置
    roiInitTable(this);
    this->text_ = UiRoiLabelArea::tr("Label").toStdString();
    this->radian_ = (0);
    this->center_ = cv::Point2f(0, 0);
    this->size_ = cv::Size2f(ROI_DEFAULT_VISIABLE_RECT.width(),
        ROI_DEFAULT_VISIABLE_RECT.height());
    color_ = QColor();
}

RoiLabelArea::RoiLabelArea(const RoiLabelArea &right)
    : Roi(right) {
    roiInitTable(this);
    this->center_ = right.center_;
    this->radian_ = right.radian_;
    this->size_ = right.size_;
}

cv::RotatedRect RoiLabelArea::minAreaRect() const {
    return cv::RotatedRect(this->center_, size_, radianToAngle(radian_));
}

// 获取roi区域的图像（超出图像范围的部分，使用patchBgra填充）
std::pair<cv::Mat, cv::RotatedRect> RoiLabelArea::roiImage(const cv::Mat &inputImage, const cv::Scalar &patchBgra, bool tryInPlace, bool isMarginTransparent) const {
    return Roi::roiImage(inputImage, patchBgra, tryInPlace, isMarginTransparent);
}

// 获取姿态
Attitude RoiLabelArea::getAttitude() const {
    Attitude ret;
    ret.score_ = 0;
    ret.radian_ = this->radian_;
    ret.center_ = this->center_;
    return ret;
}

// 判断点是否在Roi区域之内
bool RoiLabelArea::contains(const cv::Point2f &point) const {
    const cv::Point2f &pos = cvRotatedCoordinate(center_, point, -radian_);
    cv::Rect2f rect{
        center_->x - size_->width / 2,
        center_->y - size_->height / 2,
        size_->width,
        size_->height
    };
    return rect.contains(pos);
}


// 从绑定的姿态位置的区域（从this Roi对象），转成相对于图像的区域
std::shared_ptr<Roi> RoiLabelArea::attitudeToImage(const Attitude *attitude) const {
    if (attitude == nullptr) {
        // 变量不存在
        return std::dynamic_pointer_cast<Roi>(const_cast<RoiLabelArea *>(this)->shared_from_this());
    }
    else {
        std::shared_ptr<RoiLabelArea> ret = std::make_shared<RoiLabelArea>(*this);
        ret->detachAttitude(attitude);
        return ret;
    }
}

// 从相对于图像的区域，转到绑定的姿态位置的区域
std::shared_ptr<Roi> RoiLabelArea::imageToAttitude(const Attitude *attitude) const {
    if (attitude == nullptr) {
        // 变量不存在
        return std::dynamic_pointer_cast<Roi>(const_cast<RoiLabelArea *>(this)->shared_from_this());
    }
    else {
        std::shared_ptr<RoiLabelArea> ret = std::make_shared<RoiLabelArea>(*this);
        ret->attachAttitude(attitude);
        return ret;
    }
}

// 解绑姿态变量（从相对于姿态的坐标，转成图像坐标）
void RoiLabelArea::detachAttitude(const Attitude *attitude) {
    if (!attitude) return;
    this->center_ = cvAddAttitude(this->center_, *attitude);
    this->radian_ = this->radian_ + attitude->radian_;
}

// 绑定姿态变量（从图像坐标，转成相对于姿态的坐标）
void RoiLabelArea::attachAttitude(const Attitude *attitude) {
    if (!attitude) return;
    this->center_ = cvRemoveAttitude(this->center_, *attitude);
    this->radian_ = this->radian_ - attitude->radian_;
}

void RoiLabelArea::paint(UiRoi &uiRoi, QPainter &qp, bool isFirstInGroup, bool isDrawHotSpot) {
    QSizeF widgetSize = qp.clipBoundingRect().size();
    LOG_DEBUG("uiRoi paint rc = {}\n", widgetSize);

    QPointF center = uiRoi.imageToWidget(cv2qt(center_));
    double width = uiRoi.imageToWidget(size_->width);
    double height = uiRoi.imageToWidget(size_->height);
    if (!qIsFinite(center)
        || !qIsNormal(width)
        || !qIsNormal(height))
        return;

    qp.save();
    qp.setRenderHints(QPainter::Antialiasing);
    qp.rotate(radian_ * 180 / M_PI);

    center = qRotatedCoordinate(QPointF(0, 0), center, -radian_);

    const QColor &color = uiRoi.allocateColor(color_);

    // 画矩形
    qreal lineWidth = ROI_LINE_WIDTH;
    QPen pen;
    uiRoi.setPenStyle(&pen, color, lineWidth);
    pen.setCapStyle(Qt::PenCapStyle::RoundCap);
    pen.setJoinStyle(Qt::PenJoinStyle::RoundJoin);
    qp.setPen(pen);
    QRectF rect = { center.x() - width / 2, center.y() - height / 2, width, height };
    qp.drawRect(rect);

    // 画中间十字
    QColor color1;
    qreal lightness = color.lightnessF();
    lightness = lightness + (1 - lightness) * 0.5;
    color1.setHslF(color.hslHueF(), color.hslSaturationF(), lightness, color.alphaF());

    QPen pen1;
    uiRoi.setPenStyle(&pen1, color1, ROI_LINE_WIDTH);
    pen1.setStyle(Qt::PenStyle::DotLine);
    pen1.setCapStyle(Qt::PenCapStyle::RoundCap);
    pen1.setJoinStyle(Qt::PenJoinStyle::RoundJoin);
    qp.setPen(pen1);
    qp.drawLine(rect.x(), center.y(),
        rect.x() + rect.width(), center.y());

    QPen pen3;
    uiRoi.setPenStyle(&pen3, color1, ROI_LINE_WIDTH_THINE); //粗线
    pen3.setStyle(Qt::PenStyle::DotLine);
    pen3.setCapStyle(Qt::PenCapStyle::RoundCap);
    pen3.setJoinStyle(Qt::PenJoinStyle::RoundJoin);
    qp.setPen(pen3);
    qp.drawLine(center.x(), rect.y(),
        center.x(), rect.y() + rect.height());

    // 画热点
    if (isDrawHotSpot && this->isFirstInArray_ && !this->isRef_ && !uiRoi.isReadonly_) {
        QColor color2;
        qreal lightness = color.lightnessF();
        lightness = lightness * 0.9;
        color2.setHslF(color.hslHueF(), color.hslSaturationF(), lightness, color.alphaF());

        QBrush brush2(color2);
        QPen pen2;
        uiRoi.setPenStyle(&pen2, color2, lineWidth);
        qp.setPen(pen2);
        qp.setBrush(brush2);
        qreal radius = ROI_HOTSPOT_RADIUS;
        qp.drawEllipse(center, radius, radius);

        QPointF rotateCenter = { center.x() + width / 2,
                                 center.y() - height / 2 };
        uiRoi.drawRotateHandler(qp, rotateCenter, color2);
    }

    // 画标签文字
    if (!this->text_->empty()) {
        //QBrush brush4(color);
        //brush4.setStyle(Qt::BrushStyle::SolidPattern);
        QPen penText(color);
        //penText.setStyle(Qt::PenStyle::SolidLine);
        qp.setPen(penText);

        QString text = QString::fromStdString(this->text_);

        QFont font = qp.font();

        // 评估文字大小
        int minFontSize = ROI_LABEL_FONT_MIN_SIZE;
        int maxFontSize = ROI_LABEL_FONT_MAX_SIZE;
        //int fontSize = maxFontSize;
        QRect textRect;
        while (minFontSize + 1 < maxFontSize) {
            int testFontSize = (minFontSize + maxFontSize) / 2;

            font.setPointSize(testFontSize);
            qp.setFont(font);
            const QFontMetrics &fm = qp.fontMetrics();
            textRect = fm.boundingRect(text);
            if (textRect.width() + 18 < width
                && textRect.height() + 4 < height) {
                minFontSize = testFontSize;
            }
            else {
                maxFontSize = testFontSize;
            }
        }
        LOG_DEBUG("textRect = {}", textRect);

        QPointF point = { center.x() - width / 2 + ROI_LABEL_MARGIN + lineWidth, center.y() - height / 2 };
        QSize textSize = { textRect.width() + 8, textRect.height() };
        textRect = QRect{ point.toPoint(), textSize };
        // 位置保存到roi对象
        UiRoiLabelArea *roiLabelArea = dynamic_cast<UiRoiLabelArea *>(&uiRoi);
        if (roiLabelArea != nullptr && isFirstInGroup) {
            if (roiLabelArea->impl_->textRect_)
                *roiLabelArea->impl_->textRect_ = textRect;
            else
                roiLabelArea->impl_->textRect_ = std::make_shared<QRectF>(textRect);
        }

        LOG_DEBUG("textRect = {}", textRect);
        //qp.drawRect(textRect);
        uiRoi.drawHollowFont(qp, font, text, textRect, color);
        //qp.setClipRect(textRect, Qt::ClipOperation::IntersectClip);
    }

    qp.restore();
}

bool RoiLabelArea::equals(const Roi& other) const {
    RoiLabelArea* otherLabelArea = dynamic_cast<RoiLabelArea*>(const_cast<Roi*>(&other));
    if (otherLabelArea == nullptr) {
        return false;
    }
    return this->radian_ == otherLabelArea->radian_
        && this->center_ == otherLabelArea->center_
        && this->size_ == otherLabelArea->size_;
}

static std::shared_ptr<Roi> insureRoi(const std::shared_ptr<Roi> &roi) {
    if (roi) return roi;

    auto data = std::make_shared<RoiLabelArea>();
    return data;
}

UiRoiLabelArea::UiRoiLabelArea(const std::shared_ptr<Roi> &roi)
    : UiRoi(insureRoi(roi))
    , impl_(new Impl(this)) {
    PTD;
    LOG_DEBUG("new UiRoiLabelArea = {}", this);

    auto updateWidget = [=](BindingData::EventType eventType, const boost::any &eventValue, const boost::any &src) {
        impl_->data_->triggerEvent(eventType, eventValue, (src.empty() ? impl_->data_->triggerSource() : src));
        this->update();
    };

    impl_->data_ = std::dynamic_pointer_cast<RoiLabelArea>(data_);
    impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->center_), [=]() {}, updateWidget);
    impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->radian_), [=]() {}, updateWidget);
    impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->size_), [=]() {}, updateWidget);
    impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->color_), [=]() {}, updateWidget);
    impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->text_), [=]() {}, updateWidget);
    //impl_->eventHolder_ += bindDataToObject(static_cast<BindingData *>(this), static_cast<BindingData *>(&impl_->data_->boundVars_), [=]() {}, updateWidget);
}


UiRoiLabelArea::~UiRoiLabelArea() {
    LOG_DEBUG("delete UiRoiLabelArea = {}", this);
    PTD;
    impl_->eventHolder_.clear();
}


bool UiRoiLabelArea::isOnObject(const QPointF &pos, Qt::CursorShape &mouseDirection) {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    if (!layerManager || layerManager->isLayerToolDisabled(this))
        return false;

    const auto &data = impl_->data_;
    if (data->hasEmptyAttitudes())
        return false;

    QPointF pos2 = qRotatedCoordinate(cv2qt(data->center_), pos, -data->radian_);
    Qt::WindowFrameSection edge = Qt::NoSection;

    // 是否初始移动
    if (impl_->movingStartPoint_) {
        mouseDirection = Qt::CrossCursor;
    }
    // 判断是否落在圆周区域（先判断圆周避免缩放到很小没法再放大）
    else if (impl_->isOnBorder(pos2, &edge, &mouseDirection)) {
        // 抓住鼠标`
        mouseDirection = getRotatedMouseDirection(data->radian_, mouseDirection);
    }
    // 判断是否落在热点区域
    else if (impl_->isOnHotSpot_rotate(pos2)) {
        mouseDirection = Qt::OpenHandCursor;
    }
    // 判断是否落在中心热点区域
    else if (impl_->isOnHotSpot_center(pos2)) {
        mouseDirection = Qt::SizeAllCursor;
    }
    else if (impl_->isOnHotSpot_text(pos2)) {
        mouseDirection = Qt::IBeamCursor;
    }
    else {
        mouseDirection = Qt::ArrowCursor;
        return false;
    }
    return true;
}

void UiRoiLabelArea::paint(QPainter &qp, bool isDrawHotSpot) {
    if (!impl_->data_ || !impl_->data_->isInitialized_)
        return;
    const std::vector<std::shared_ptr<Roi>> &rois = impl_->data_->getExtRoiByAttitude();

    bool isFirst = true;
    for (const std::shared_ptr<Roi> &roi : rois) {
        // (优化) 借用下本对象，临时替换克隆对象的数据
        auto layerTool = this->data_;
        this->data_ = roi;
        OnScopeExit onScopeExit([&] {this->data_ = layerTool; });

        // 绘画本组roi
        roi->isFirstInArray_ = isFirst;
        roi->paint(*this, qp,
            isFirst,
            (isFirst ? (isDrawHotSpot && !impl_->movingStartPoint_) : false));
        isFirst = false;
    }
}

bool UiRoiLabelArea::Impl::isOnHotSpot_rotate(const QPointF &pos) const {
    const auto &data = this->data_;
    QPointF rotatePoint = { data->center_->x + data->size_->width / 2 + thiz_->widgetToImage(ROI_HOTSPOT_DISTANCE),
                            data->center_->y - data->size_->height / 2 - thiz_->widgetToImage(ROI_HOTSPOT_DISTANCE) };
    qreal r = thiz_->widgetToImage(ROI_HOTSPOT_RADIUS + ROI_MASK_MARGIN);
    if (qDistance2(pos, rotatePoint) <= r * r)
        return true;
    else
        return false;
}

bool UiRoiLabelArea::Impl::isOnHotSpot_text(const QPointF &pos) const {

    if (!this->textRect_)
        return false;

    const auto &data = this->data_;
    // 注意 textRect_ 相对于窗口的旋转后的坐标

    // 相对于窗口摆正后的坐标
    QPointF textPos = qRotatedCoordinate(QPointF(0, 0), this->textRect_->topLeft(), data->radian_);
    // 相对于原图摆正后的坐标
    textPos = thiz_->widgetToImage(textPos);

    // 相对于roi摆正后的坐标
    textPos = qRotatedCoordinate(cv2qt(data->center_), textPos, -data->radian_);

    //QPointF pos2 = qRotatedCoordinate(cv2qt(data->center_), pos, data->radian_);
    QRectF rextRect = { textPos, thiz_->widgetToImage(this->textRect_->size()) };

    LOG_DEBUG("textRect_ = {}, {}", rextRect, pos);
    LOG_DEBUG("rextRect.isOnObject(pos) = {}", rextRect.contains(pos));

    if (rextRect.contains(pos))
        return true;

    return false;
}

bool UiRoiLabelArea::Impl::isOnHotSpot_center(const QPointF &pos) const {
    qreal r = thiz_->widgetToImage(ROI_HOTSPOT_RADIUS + ROI_MASK_MARGIN);
    const auto &data = this->data_;
    if (qDistance2(pos, cv2qt(data->center_)) <= r * r)
        return true;
    else
        return false;
}

bool UiRoiLabelArea::Impl::isOnBorder(const QPointF &pos, Qt::WindowFrameSection *edge, Qt::CursorShape *mouseDirection) const {
    //  落入大框不落入小框内
    double halfBorder = thiz_->widgetToImage(ROI_MASK_MARGIN + ROI_LINE_WIDTH/2);
    const auto &data = this->data_;
    QRectF bigRect = { data->center_->x - data->size_->width / 2 - halfBorder,
                       data->center_->y - data->size_->height / 2 - halfBorder,
                       data->size_->width + halfBorder * 2,
                       data->size_->height + halfBorder * 2 };
    QRectF smallRect = { data->center_->x - data->size_->width / 2 + halfBorder,
                         data->center_->y - data->size_->height / 2 + halfBorder,
                         std::max(data->size_->width - halfBorder * 2, 0.),
                         std::max(data->size_->height - halfBorder * 2, 0.) };

    bool inBigRect = bigRect.contains(pos);
    bool inSmallRect = smallRect.contains(pos);
    bool matched = (inBigRect && !inSmallRect);

    if (matched && edge != nullptr && mouseDirection != nullptr) {
        // 计算鼠标所在何处边沿
        double r2 = (halfBorder) * (halfBorder); // 角度热点区域的半径的平方
        if (qDistance2(pos, QPointF(data->center_->x - data->size_->width / 2, data->center_->y - data->size_->height / 2)) <= r2) {
            *edge = Qt::TopLeftSection;
            *mouseDirection = Qt::SizeFDiagCursor;
        }
        else if (qDistance2(pos, QPointF(data->center_->x + data->size_->width / 2, data->center_->y - data->size_->height / 2)) <= r2) {
            *edge = Qt::TopRightSection;
            *mouseDirection = Qt::SizeBDiagCursor;
        }
        else if (qDistance2(pos, QPointF(data->center_->x - data->size_->width / 2, data->center_->y + data->size_->height / 2)) <= r2) {
            *edge = Qt::BottomLeftSection;
            *mouseDirection = Qt::SizeBDiagCursor;
        }
        else if (qDistance2(pos, QPointF(data->center_->x + data->size_->width / 2, data->center_->y + data->size_->height / 2)) <= r2) {
            *edge = Qt::BottomRightSection;
            *mouseDirection = Qt::SizeFDiagCursor;
        }
        else if (bigRect.left() <= pos.x() && smallRect.left() >= pos.x()) {
            *edge = Qt::LeftSection;
            *mouseDirection = Qt::SizeHorCursor;
        }
        else if (bigRect.right() >= pos.x() && smallRect.right() <= pos.x()) {
            *edge = Qt::RightSection;
            *mouseDirection = Qt::SizeHorCursor;
        }
        else if (bigRect.top() <= pos.y() && smallRect.top() >= pos.y()) {
            *edge = Qt::TopSection;
            *mouseDirection = Qt::SizeVerCursor;
        }
        else if (bigRect.bottom() >= pos.y() && smallRect.bottom() <= pos.y()) {
            *edge = Qt::BottomSection;
            *mouseDirection = Qt::SizeVerCursor;
        }
        else {
            *edge = Qt::NoSection;
            *mouseDirection = Qt::ArrowCursor;
        }
    }

    return matched;
}

void UiRoiLabelArea::Impl::showPosition() {
    std::string text;
    if (::abs(::fmod(data_->radian_, 360.0)) < 1e-2) {
        cv::Point2f pos = data_->center_ - cv::Point2f(data_->size_ / 2.0f);
        text = fmt::format("pos={:.3f}, size={:.3f}", pos, data_->size_);
    }
    else {
        text = fmt::format("center={:.3f}, size={:.3f}, angle={:3f}", data_->center_, data_->size_, radianToAngle(data_->radian_));
    }

    thiz_->showStatusMessage(QString::fromStdString(text), 3000);
}

promise::Promise UiRoiLabelArea::runInitialize() {
    PTD;
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    this->widget()->grabMouse(Qt::CrossCursor);
    impl_->data_->size_ = cv::Size2f(0, 0);
    impl_->data_->center_ = cv::Point2f(0, 0);
    impl_->movingStartPoint_ = std::make_shared<QPointF>(cv2qt(impl_->data_->center_));

    // 设定移动中的顶点

    // 等待左键点击
    layerManager->setFocusedLayerTool(this);
    return pendingTask_ = layerManager->listenEvents(PM_LOC, this,
        // 鼠标移动，根据位置设置鼠标形状
        QEvent::HoverMove,
        QEvent::MouseMove,
        [=](QEvent *event, const promise::Defer &defer) {
            PTD;
            QPointF pos = widgetToImage(getMousePos(event));
            auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);
            impl_->data_->center_ = qt2cv(pos);
            this->update();

            // 设定移动中的顶点
            this->widget()->setCursor(Qt::CrossCursor);
        },

        QEvent::MouseButtonPress,
        [=](QEvent *event, const promise::Defer &defer) {
            PTD;

            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return;

            if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                // 检测鼠标位置落在控件之内
                QPoint pos = getMousePos(event);
                bool isOnWidget = this->widget()->rect().contains(pos);
                if(isOnWidget)
                    defer.resolve(PM_LOC, mouseEvent);
            }
            else
                defer.resolve(PM_LOC, mouseEvent);
        }
    )

    // 判断鼠标事件类型
    .then(PM_LOC, [=](QMouseEvent *mouseEvent) {
        PTD;
        if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
            PTD;
            auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);
            impl_->movingStartPoint_ = std::make_shared<QPointF>(widgetToImage(mouseEvent->pos()));
            impl_->data_->isInitialized_ = true;
            impl_->data_->center_ = qt2cv(*impl_->movingStartPoint_);
            impl_->data_->size_ = { 0, 0 };
            this->widget()->setCursor(Qt::SizeFDiagCursor);
            impl_->showPosition();
            this->update();
        }
        else {
            // 取消ROI
            PTD;
            throw mouseEvent;
        }
    }).

    // 不断等待更多鼠标事件
    then(PM_LOC, [=]() {
        PTD;
        // 设定鼠标独占状态
        layerManager->setFocusedLayerTool(this);

        return layerManager->listenEvents(PM_LOC, this,
            // 鼠标移动，根据位置设置鼠标形状
            QEvent::HoverMove,
            QEvent::MouseMove,
            [=](QEvent *event, const promise::Defer &defer) {
                QPointF pos = widgetToImage(getMousePos(event));

                auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);

                // 设定移动中的顶点
                impl_->data_->center_ = qt2cv((pos + *impl_->movingStartPoint_) / 2);
                impl_->data_->size_ = cv::Size2f(::abs(pos.x() - impl_->movingStartPoint_->x()),
                                                 ::abs(pos.y() - impl_->movingStartPoint_->y()));

                if ((pos.x() < impl_->movingStartPoint_->x() && pos.y() < impl_->movingStartPoint_->y())
                    || (pos.x() >= impl_->movingStartPoint_->x() && pos.y() >= impl_->movingStartPoint_->y())) {
                    this->widget()->setCursor(Qt::SizeFDiagCursor); // ⤡
                }
                else {
                    this->widget()->setCursor(Qt::SizeBDiagCursor); // ⤡
                }
                impl_->showPosition();
                this->update();
            },

            // 鼠标单击事件处理
            QEvent::MouseButtonRelease,
            QEvent::MouseButtonPress,
            QEvent::MouseButtonDblClick,
            [=](QEvent *event, const promise::Defer &defer) {
                QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
                if (!mouseEvent) return;
                QPointF pos = widgetToImage(mouseEvent->pos());

                auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);

                impl_->data_->center_ = qt2cv((pos + *impl_->movingStartPoint_) / 2);
                impl_->data_->size_ = cv::Size2f(::abs(pos.x() - impl_->movingStartPoint_->x()),
                                                 ::abs(pos.y() - impl_->movingStartPoint_->y()));
                if (impl_->data_->size_->width == 0 && impl_->data_->size_->height == 0) {
                    impl_->data_->size_ = cv::Size2f((float)ROI_DEFAULT_MIN_SIZE,
                                                     (float)(ROI_DEFAULT_MIN_SIZE * 2 / 3.0));
                }
                impl_->movingStartPoint_.reset();

                impl_->showPosition();
                this->update();
                defer.resolve(PM_LOC);
            }
        );
    }).

    // 取消事件独占状态
    finally(PM_LOC, [=]() {
        PTD;
        this->widget()->releaseMouse();
        this->widget()->setCursor(Qt::ArrowCursor);
        layerManager->setFocusedLayerTool(nullptr);
        layerManager->clearInitialingTask();
    }).

    then(PM_LOC, [=]() {
        this->triggerEvent(BindingData::kInit);
        return runWorkaroundMaskCursor(Qt::ArrowCursor);
    }).

    // 转到可编辑状态
    then(PM_LOC, [=](){
        PTD;
        return this->runEdit();
    }).

    // 状态机结束处理
    finally(PM_LOC, [=]() {
        // TODO
        PTD;
        layerManager->remove(this);
        pendingTask_.clear();
    });
}

promise::Promise UiRoiLabelArea::runEdit() {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();


    auto runEditOne = [=] {
        return layerManager->listenEvents(PM_LOC, this,

            // 鼠标移动，根据位置设置鼠标形状
            QEvent::HoverMove,
            QEvent::MouseMove,
            [=](QEvent *event, const promise::Defer &defer) {
                PTD;
                QPointF pos = widgetToImage(getMousePos(event));

                // 判断是否落在周边区域（先判断周边避免缩放到很小没法再放大）
                Qt::CursorShape mouseDirection = Qt::ArrowCursor;
                if (isOnObject(pos, mouseDirection)) {
                    this->widget()->setCursor(mouseDirection);
                }
            },

            // 鼠标点击，根据位置判断进入其他状态
            QEvent::MouseButtonPress,
            [=](QEvent *event, const promise::Defer &defer) {
                PTD;
                if (getData()->hasEmptyAttitudes())
                    return;

                QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
                if (!mouseEvent) return;

                // 获取姿态调整后的位置
                const std::shared_ptr<RoiLabelArea> &data = impl_->data_;
                QPointF pos = qRotatedCoordinate(cv2qt(data->center_), widgetToImage(mouseEvent->pos()), -data->radian_);

                // 判断是否落在边的区域（先判断圆周避免缩放到很小没法再放大）
                Qt::WindowFrameSection edge = Qt::NoSection;
                Qt::CursorShape mouseDirection = Qt::ArrowCursor;
                if (impl_->isOnBorder(pos, &edge, &mouseDirection)) {
                    if (mouseEvent->buttons().testFlag(Qt::RightButton)) {
                        runContextMenu(mouseEvent->pos(), {}).then(PM_LOC, defer);
                        return;
                    }
                    else if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                        layerManager->setFocusedLayerTool(this);
                        runResize(edge, mouseDirection).finally(PM_LOC, [=]() {layerManager->setFocusedLayerTool(nullptr); }).then(PM_LOC, defer);
                        return;
                    }
                }
                // 判断是否落在热点区域
                else if (impl_->isOnHotSpot_rotate(pos)) {
                    layerManager->setFocusedLayerTool(this);
                    runRotate().finally(PM_LOC, [=]() {layerManager->setFocusedLayerTool(nullptr); }).then(PM_LOC, defer);
                    return;
                }
                // 判断是否落在中心热点区域
                else if (impl_->isOnHotSpot_center(pos)) {
                    if (mouseEvent->buttons().testFlag(Qt::RightButton)) {
                        runContextMenu(mouseEvent->pos(), {}).then(PM_LOC, defer);
                        return;
                    }
                    else if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                        layerManager->setFocusedLayerTool(this);
                        runMove().finally(PM_LOC, [=]() {layerManager->setFocusedLayerTool(nullptr); }).then(PM_LOC, defer);
                        return;
                    }
                }
                // 判断是否落在文字上
                else if (impl_->isOnHotSpot_text(pos)) {
                    if (mouseEvent->buttons().testFlag(Qt::RightButton)) {
                        runContextMenu(mouseEvent->pos(), {}).then(PM_LOC, defer);
                        return;
                    }
                    else if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                        layerManager->setFocusedLayerTool(this);
                        runModifyText(mouseEvent->pos()).finally(PM_LOC, [=]() {layerManager->setFocusedLayerTool(nullptr); }).then(PM_LOC, defer);
                        return;
                    }
                }

                this->widget()->setCursor(Qt::ArrowCursor);
        });
    };

    return pendingTask_ = (data_->isRef_ || this->isReadonly_)
        ? promise::newPromise(PM_LOC)
        : promise::doWhile(PM_LOC, [=](const promise::DeferLoop &loop) {
            runEditOne().then(PM_LOC, loop);
        }).finally(PM_LOC, [=]() {
            PTD;
            layerManager->remove(this);
            pendingTask_.clear();
        });
}

promise::Promise UiRoiLabelArea::runRotate() {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    // 抓住鼠标
    this->widget()->grabMouse(Qt::ClosedHandCursor);

    // 旋转状态
    return layerManager->listenEvents(PM_LOC, this,

        // 鼠标移动，旋转本组件
        QEvent::MouseMove,
        [=](QEvent *event, const promise::Defer &defer) {
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return;

            auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);

            const QPointF &pos = widgetToImage(mouseEvent->pos());
            LOG_DEBUG("mouse = {}\n", mouseEvent->pos());

            // 获取姿态调整后的位置
            //const std::shared_ptr<Attitude> &attitude = impl_->data_->getAttitude0();
            const std::shared_ptr<RoiLabelArea> &data = impl_->data_;
            data->radian_ = (::atan2(pos.y() - data->center_->y, pos.x() - data->center_->x)
                            + ::atan2(data->size_->height, data->size_->width));

            // 转换为不含姿态调整的位置
            //impl_->data_->imageToAttitude(data, attitude.get());
            //QPointF pos = qRotatedCoordinate(impl_->data_->center_, mouseEvent->pos(), -impl_->data_->radian_);
            impl_->showPosition();
            this->update();
        },

        // 鼠标松开
        QEvent::MouseButtonRelease,
        [=](QEvent *event, const promise::Defer &defer) {
            defer.resolve(PM_LOC);
        }
    ).finally(PM_LOC, [=]() {
        this->widget()->releaseMouse();
    });
}

promise::Promise UiRoiLabelArea::runMove() {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    // 抓住鼠标
    PTD;
    this->widget()->grabMouse(Qt::SizeAllCursor);

    // 移动状态
    return layerManager->listenEvents(PM_LOC, this,
        // 鼠标移动，移动本组件
        QEvent::MouseMove,
        [=](QEvent *event, const promise::Defer &defer) {
            PTD;
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return;

            auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);

            const QPointF &pos = widgetToImage(mouseEvent->pos());

            // 获取姿态调整后的位置
            //const std::shared_ptr<Attitude> &attitude = impl_->data_->getAttitude0();
            const std::shared_ptr<RoiLabelArea> &data = impl_->data_;
            data->center_ = qt2cv(pos);
            // 转换为不含姿态调整的位置
            //impl_->data_->imageToAttitude(data, attitude.get());

            layerManager->notifyMove(this);
            impl_->showPosition();
            this->update();
        },

        // 鼠标松开
        QEvent::MouseButtonRelease,
        [=](QEvent *event, const promise::Defer &defer) {
            defer.resolve(PM_LOC);
        }
    ).finally(PM_LOC, [=]() {
        this->widget()->releaseMouse();
        layerManager->notifyMove(this);
    });
}

promise::Promise UiRoiLabelArea::runResize(Qt::WindowFrameSection edge, const Qt::CursorShape &mouseDirection) {
    std::shared_ptr<LayerManager> layerManager = layerManager_.lock();
    // 尺寸拉伸状态

    // 获取姿态调整后的位置
    const std::shared_ptr<RoiLabelArea> &data = impl_->data_;
    QPointF center = qRotatedCoordinate(QPointF(0, 0), cv2qt(data->center_), -data->radian_);
    auto left = std::make_shared<double>(center.x() - data->size_->width / 2);
    auto right = std::make_shared<double>(center.x() + data->size_->width / 2);
    auto top = std::make_shared<double>(center.y() - data->size_->height / 2);
    auto bottom = std::make_shared<double>(center.y() + data->size_->height / 2);

    PTD;
    // 抓住鼠标
    this->widget()->grabMouse(getRotatedMouseDirection(data->radian_, mouseDirection));

    return layerManager->listenEvents(PM_LOC, this,
        // 鼠标移动，拉伸
        QEvent::MouseMove,
        [=](QEvent *event, const promise::Defer &defer) {
            PTD;
            QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);
            if (!mouseEvent) return;

            auto onScopeExit = this->data_->scopedTriggerSource(Widget::kFromConfigRois);

            // 获取姿态调整后的位置
            //const std::shared_ptr<Attitude> &attitude = impl_->data_->getAttitude0();
            const std::shared_ptr<RoiLabelArea> &data = impl_->data_;

            // 拉伸时中心点会移动，采用相对于原点的坐标判断
            QPointF pos = qRotatedCoordinate(QPointF(0, 0), widgetToImage(mouseEvent->pos()), -data->radian_);

            // 保障鼠标在矩形的边上
            // 中心点会变化，保障其他边位置不变，
            switch (edge) {
            case Qt::LeftSection: {
                // 仅改变左边
                *left = pos.x();
                break;
            }
            case Qt::TopSection: {
                // 仅改变上边
                *top = pos.y();
                break;
            }
            case Qt::RightSection: {
                // 仅改变右边
                *right = pos.x();
                break;
            }
            case Qt::BottomSection: {
                // 仅改变下边
                *bottom = pos.y();
                break;
            }
            case Qt::TopLeftSection: {
                // 改变左上边
                *left = pos.x();
                *top = pos.y();
                break;
            }
            case Qt::TopRightSection: {
                // 改变右上边
                *right = pos.x();
                *top = pos.y();
                break;
            }
            case Qt::BottomLeftSection: {
                // 改变左下边
                *left = pos.x();
                *bottom = pos.y();
                break;
            }
            case Qt::BottomRightSection: {
                // 改变右下边
                *right = pos.x();
                *bottom = pos.y();
                break;
            }
            default:
                // 同比例拉伸横纵坐标
                ;
            }

            data->size_ = cv::Size2f(::abs(*right - *left),
                                     ::abs(*bottom - *top));
            QPointF center = QPointF((*left + *right) / 2, (*top + *bottom) / 2);
            data->center_ = qt2cv(qRotatedCoordinate(QPointF(0, 0), center, data->radian_));
            // 转换为不含姿态调整的位置
            //impl_->data_->imageToAttitude(data, attitude.get());
            //impl_->data_->size_ = data->size_;

            layerManager->notifyMove(this);
            impl_->showPosition();
            this->update();
        },

        // 鼠标松开
        QEvent::MouseButtonRelease,
        [=](QEvent *event, const promise::Defer &defer) {
            defer.resolve(PM_LOC);
        }
    ).finally(PM_LOC, [=]() {
        this->widget()->releaseMouse();
        layerManager->notifyMove(this);
    });
}



promise::Promise UiRoiLabelArea::runContextMenu(const QPointF &mousePos, const std::function<void(QMenu *, const FnAddMenu &)> &onMenuCreated) {
    return UiRoi::runContextMenu(mousePos, [=](QMenu *menu, const FnAddMenu &addMenu) {

        QAction *action = menu->findChild<QAction *>("actionRemove");
        if (action != nullptr) {
            action->setText(tr("Remove the label text"));
        }

        QAction *actionEditRoiText = menu->findChild<QAction *>("actionEditRoiText");
        if (actionEditRoiText != nullptr) {
            actionEditRoiText->setText(tr("Edit label text"));
        }

        // 允许继承者定制菜单
        if (onMenuCreated)
            onMenuCreated(menu, addMenu);
    });
}
