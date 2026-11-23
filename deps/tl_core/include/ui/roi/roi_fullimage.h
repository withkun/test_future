#pragma once
#ifndef INC_ROI_FULLIMAGE_H_
#define INC_ROI_FULLIMAGE_H_

#include "../roi.h"
#include "promise-cpp/add_ons/qt/promise_qt.hpp"
#include <QCursor>
#include <QPointF>

#define ZOOM_MIN_PIXEL 5
//#define ZOOM_MAX_VALUE 10 //使用ZOOM_MIN_PIXEL确定最大zoom时显示的最少像素数目
#define ZOOM_MIN_VALUE 0.5
#define ZOOM_STEP      1.1

// 矩形 ROI 区域定义
struct EXPORTED RoiFullImage : public Roi {
    RoiFullImage();
    RoiFullImage(const RoiFullImage &right);

    cv::RotatedRect minAreaRect() const override; // 获取最小外接矩形  

    // 获取roi区域的图像（超出图像范围的部分，使用patchBgra填充）  
    // tryInPlace: true 输出图像尽量在原图上构建; false 不影响原图  
    // isMarginTransparent: roi区域外的设置为透明区域  
    // 返回值: 裁剪后的图像和实际旋转区域  
    std::pair<cv::Mat, cv::RotatedRect> roiImage(const cv::Mat &inputImage, const cv::Scalar &patchBgra, bool tryInPlace, bool isMarginTransparent) const override;
    
    // 获取姿态  
    Attitude getAttitude() const override;

    bool contains(const cv::Point2f &point) const override; // 判断点是否在Roi区域之内  

    void paint(UiRoi &uiRoi, QPainter &qp, bool isFirstInGroup, bool isDrawHotSpot) override;

    // 具体Roi对象比较
    bool equals(const Roi& other) const override;

    DataProperty<double>  zoom_;          // 放大倍数
    DataProperty<cv::Point2f> zoomCenter_;// 放大区域中心在整体图像的位置（比例 0 - 1）
};

// 处理整个图像拖动、缩放等事件，并不需要圈出一个区域
struct EXPORTED UiRoiFullImage : public UiRoi {
    Q_OBJECT
public:
    UiRoiFullImage(const std::shared_ptr<Roi> &roi);
    ~UiRoiFullImage();
    void initialize();
    void paint(QPainter &qp, bool isDrawHotSpot) override;

    // 运行状态机
    promise::Promise runMove();             // 移动状态
    promise::Promise runSelectImageArea();  // 选择状态

    // 调整中心点以避免缩放或移动出界
    static QPointF adjustZoomCenter(const QPointF &center, double zoom);

private:

    // 不用的函数
    virtual bool isOnObject(const QPointF &pos, Qt::CursorShape &mouseDirection) override;
    virtual promise::Promise runInitialize() override; // 初始状态
    virtual promise::Promise runEdit() override;
    promise::Promise runMoving(const QPointF &startPos);             // 移动中状态
    promise::Promise runSelectingImageArea(const QPointF &startPos); // 选择中状态

    friend struct EXPORTED RoiFullImage;

    class Impl;
    std::unique_ptr<Impl> impl_;
};


#endif

