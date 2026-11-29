#include "TimerWidget.h"
#include "ui_TimerWidget.h"
#include <QTimer>
#include "mLicense.h"
#include "mylabel.h"
#include "mAppConfiguration.h"
TimerWidget::TimerWidget(QWidget* parent) :
    QWidget(parent),
    ui(new Ui::TimerWidget)
{
    ui->setupUi(this);
    initForm();
    connect(m_timer, &QTimer::timeout, this, &TimerWidget::timeEnd);
}

TimerWidget::~TimerWidget()
{
    delete ui;
}

//��ʼ��
void TimerWidget::initForm()
{
    //���ñ���ɫ��qss
    QString strStyle = "QWidget#TimerWidget{background-color:rgb(68,85,123);}";
    setStyleSheet(strStyle);

    setFixedSize(300, 300);
    ui->m_timer->setFixedSize(250, 250);
    ui->m_startBtn->setText("��ʼ");
    ui->m_startBtn->hide();
    m_timer = new QTimer(this);
    m_time = 99;
    Common::mLicense* license = new Common::mLicense(MAppConfiguration::mAppConfiguration::getInstance()->_workingDir);
    //0��ȷ  1�����ļ�ʧ��  2�ļ������� 3����ȷ 4���֤����
    //state�������֤��״̬���Լ�����ʱ����Ϊ0 
    int state = license->checkLicense();
    int Day = license->getRemainDay();
    if (Day == -1)
        Day = 0;
    ui->m_timer->setTime(Day);
}

void TimerWidget::setTimer(int day)
{
    ui->m_timer->setTime(day);
}

//��ʼ
void TimerWidget::on_m_startBtn_clicked()
{
    //ÿ10����ִ��һ��
    //ÿ10����ˢ��һ��Ϊ���ý�����������
    m_timer->start(10);
}

void TimerWidget::timeEnd()
{
    //���С��0ֹͣ��ʱ
    if (m_time < 0)
    {
        m_timer->stop();
        return;
    }
    ui->m_timer->setTime(m_time);
    m_time--;
}

