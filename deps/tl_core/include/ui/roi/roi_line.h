#ifndef INC_ROI_LINE_H_
#define INC_ROI_LINE_H_
#pragma once

#include "../roi.h"
#include "promise-cpp/add_ons/qt/promise_qt.hpp"
#include <QCursor>
#include <QPointF>

struct EXPORTED RoiLine : public Roi {
    RoiLine();
    RoiLine(const RoiLine &right);

    cv::RotatedRect minAreaRect() const override; // 获取最小外接矩形  

    // 获取roi区域的图像（超出图像范围的部分，使用patchBgra填充）  
    // tryInPlace: true 输出图像尽量在原图上构建; false 不影响原图  
    // isMarginTransparent: roi区域外的设置为透明区域  
    // 返回值: 裁剪后的图像和实际旋转区域  
    std::pair<cv::Mat, cv::RotatedRect> roiImage(const cv::Mat &inputImage, const cv::Scalar &patchBgra, bool tryInPlace, bool isMarginTransparent) const override;

    // 获取姿态  
    Attitude getAttitude() const override;
    // 获取中心
    cv::Point2f getCenter() const override;

    bool contains(const cv::Point2f &point) const override; // 判断点是否在Roi区域之内  
    
    // 从绑定的姿态位置的区域（从this Roi对象），转成相对于图像的区域
    std::shared_ptr<Roi> attitudeToImage(const Attitude *attitude) const override;
    // 从相对于图像的区域，转到绑定的姿态位置的区域
    std::shared_ptr<Roi> imageToAttitude(const Attitude *attitude) const override;
    // 解绑姿态变量（从相对于姿态的坐标，转成图像坐标）
    void detachAttitude(const Attitude *attitude) override;
    // 绑定姿态变量（从图像坐标，转成相对于姿态的坐标）
    void attachAttitude(const Attitude *attitude) override;
    
    void paint(UiRoi &uiRoi, QPainter &qp, bool isFirstInGroup, bool isDrawHotSpot)override;

    // 具体Roi对象比较
    bool equals(const Roi& other) const override;

    DataProperty<cv::Point2f> start_;  // 起点
    DataProperty<cv::Point2f> end_;    // 终点
};

struct UiRoiLine : public UiRoi {
    Q_OBJECT
public:
    UiRoiLine(const std::shared_ptr<Roi> &roi);
    virtual ~UiRoiLine();
    virtual bool isOnObject(const QPointF &pos, Qt::CursorShape &mouseDirection) override;
    virtual void paint(QPainter &qp, bool isDrawHotSpot) override;

    // 运行状态机
    virtual promise::Promise runInitialize() override; // 初始状态，自由绘制
    virtual promise::Promise runEdit() override;       // 绘制完可编辑状态
    promise::Promise runMove(const QPointF &startPos); // 移动状态

    // 尺寸拉伸状态
    // 参数 resizePoint:  被拉伸的点
    promise::Promise runResize(DataProperty<cv::Point2f> &resizePoint);

    promise::Promise runContextMenu(const QPointF &mousePos, const std::function<void(QMenu *, const FnAddMenu &)> &onMenuCreated) override; // 右键菜单
private:
    friend struct EXPORTED RoiLine;
    class Impl;
    std::unique_ptr<Impl> impl_;
};

#endif

