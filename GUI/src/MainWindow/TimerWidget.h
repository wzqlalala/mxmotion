#ifndef TIMERWIDGET_H
#define TIMERWIDGET_H

#include <QWidget>

class QTimer;

namespace Ui {
    class TimerWidget;
}

class TimerWidget : public QWidget
{
    Q_OBJECT

public:
    explicit TimerWidget(QWidget* parent = nullptr);
    ~TimerWidget();
    //��ʼ��
    void initForm();
    void setTimer(int day);
private slots:
    void on_m_startBtn_clicked();
    void timeEnd();
private:
    Ui::TimerWidget* ui;
    double m_time;//ʱ��
    QTimer* m_timer;//��ʱ�������ڸ���ʱ������ʱ��
};

#endif // TIMERWIDGET_H

