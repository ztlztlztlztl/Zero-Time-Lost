#include "calendaralmanac.h"
#include "cloudconnection.h"
#include "paths.h"
#include <QCoreApplication>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>

namespace {
struct LunarYearInfo {
    int firstYmd;
    int leapMonth;
    quint16 monthMask;
};

static const LunarYearInfo kLunarYears[201] = {
{19000131, 8, 0x16d2},
{19010219, 0, 0x0752},
{19020208, 0, 0x0ea5},
{19030129, 5, 0x164a},
{19040216, 0, 0x064b},
{19050204, 0, 0x0a9b},
{19060125, 4, 0x1556},
{19070213, 0, 0x056a},
{19080202, 0, 0x0b59},
{19090122, 2, 0x1752},
{19100210, 0, 0x0752},
{19110130, 6, 0x1b25},
{19120218, 0, 0x0b25},
{19130206, 0, 0x0a4b},
{19140126, 5, 0x14ab},
{19150214, 0, 0x02ad},
{19160203, 0, 0x056b},
{19170123, 2, 0x0b69},
{19180211, 0, 0x0da9},
{19190201, 7, 0x1d92},
{19200220, 0, 0x0e92},
{19210208, 0, 0x0d25},
{19220128, 5, 0x1a4d},
{19230216, 0, 0x0a56},
{19240205, 0, 0x02b6},
{19250124, 4, 0x15b5},
{19260213, 0, 0x06d4},
{19270202, 0, 0x0ea9},
{19280123, 2, 0x1e92},
{19290210, 0, 0x0e92},
{19300130, 6, 0x0d26},
{19310217, 0, 0x052b},
{19320206, 0, 0x0a57},
{19330126, 5, 0x12b6},
{19340214, 0, 0x0b5a},
{19350204, 0, 0x06d4},
{19360124, 3, 0x0ec9},
{19370211, 0, 0x0749},
{19380131, 7, 0x1693},
{19390219, 0, 0x0a93},
{19400208, 0, 0x052b},
{19410127, 6, 0x0a5b},
{19420215, 0, 0x0aad},
{19430205, 0, 0x056a},
{19440125, 4, 0x1b55},
{19450213, 0, 0x0ba4},
{19460202, 0, 0x0b49},
{19470122, 2, 0x1a93},
{19480210, 0, 0x0a95},
{19490129, 7, 0x152d},
{19500217, 0, 0x0536},
{19510206, 0, 0x0aad},
{19520127, 5, 0x15aa},
{19530214, 0, 0x05b2},
{19540203, 0, 0x0da5},
{19550124, 3, 0x1d4a},
{19560212, 0, 0x0d4a},
{19570131, 8, 0x0a95},
{19580218, 0, 0x0a97},
{19590208, 0, 0x0556},
{19600128, 6, 0x0ab5},
{19610215, 0, 0x0ad5},
{19620205, 0, 0x06d2},
{19630125, 4, 0x0ea5},
{19640213, 0, 0x0ea5},
{19650202, 0, 0x064a},
{19660121, 3, 0x0c97},
{19670209, 0, 0x0a9b},
{19680130, 7, 0x155a},
{19690217, 0, 0x056a},
{19700206, 0, 0x0b69},
{19710127, 5, 0x1752},
{19720215, 0, 0x0b52},
{19730203, 0, 0x0b25},
{19740123, 4, 0x164b},
{19750211, 0, 0x0a4b},
{19760131, 8, 0x14ab},
{19770218, 0, 0x02ad},
{19780207, 0, 0x056d},
{19790128, 6, 0x0b69},
{19800216, 0, 0x0da9},
{19810205, 0, 0x0d92},
{19820125, 4, 0x1d25},
{19830213, 0, 0x0d25},
{19840202, 10, 0x1a4d},
{19850220, 0, 0x0a56},
{19860209, 0, 0x02b6},
{19870129, 6, 0x05b5},
{19880217, 0, 0x06d5},
{19890206, 0, 0x0ea9},
{19900127, 5, 0x1e92},
{19910215, 0, 0x0e92},
{19920204, 0, 0x0d26},
{19930123, 3, 0x0a56},
{19940210, 0, 0x0a57},
{19950131, 8, 0x14d6},
{19960219, 0, 0x035a},
{19970207, 0, 0x06d5},
{19980128, 5, 0x16c9},
{19990216, 0, 0x0749},
{20000205, 0, 0x0693},
{20010124, 4, 0x152b},
{20020212, 0, 0x052b},
{20030201, 0, 0x0a5b},
{20040122, 2, 0x155a},
{20050209, 0, 0x056a},
{20060129, 7, 0x1b55},
{20070218, 0, 0x0ba4},
{20080207, 0, 0x0b49},
{20090126, 5, 0x1a93},
{20100214, 0, 0x0a95},
{20110203, 0, 0x052d},
{20120123, 4, 0x0aad},
{20130210, 0, 0x0ab5},
{20140131, 9, 0x15aa},
{20150219, 0, 0x05d2},
{20160208, 0, 0x0da5},
{20170128, 6, 0x1d4a},
{20180216, 0, 0x0d4a},
{20190205, 0, 0x0c95},
{20200125, 4, 0x152e},
{20210212, 0, 0x0556},
{20220201, 0, 0x0ab5},
{20230122, 2, 0x15b2},
{20240210, 0, 0x06d2},
{20250129, 6, 0x0ea5},
{20260217, 0, 0x0725},
{20270206, 0, 0x064b},
{20280126, 5, 0x0c97},
{20290213, 0, 0x0cab},
{20300203, 0, 0x055a},
{20310123, 3, 0x0ad6},
{20320211, 0, 0x0b69},
{20330131, 11, 0x1752},
{20340219, 0, 0x0b52},
{20350208, 0, 0x0b25},
{20360128, 6, 0x1a4b},
{20370215, 0, 0x0a4b},
{20380204, 0, 0x04ab},
{20390124, 5, 0x055b},
{20400212, 0, 0x05ad},
{20410201, 0, 0x0b6a},
{20420122, 2, 0x1b52},
{20430210, 0, 0x0d92},
{20440130, 7, 0x1d25},
{20450217, 0, 0x0d25},
{20460206, 0, 0x0a55},
{20470126, 5, 0x14ad},
{20480214, 0, 0x04b6},
{20490202, 0, 0x05b5},
{20500123, 3, 0x0daa},
{20510211, 0, 0x0ec9},
{20520201, 8, 0x1e92},
{20530219, 0, 0x0e92},
{20540208, 0, 0x0d26},
{20550128, 6, 0x0a56},
{20560215, 0, 0x0a57},
{20570204, 0, 0x04d6},
{20580124, 4, 0x06d5},
{20590212, 0, 0x0755},
{20600202, 0, 0x0749},
{20610121, 3, 0x0e93},
{20620209, 0, 0x0693},
{20630129, 7, 0x152b},
{20640217, 0, 0x052b},
{20650205, 0, 0x0a5b},
{20660126, 5, 0x155a},
{20670214, 0, 0x056a},
{20680203, 0, 0x0b65},
{20690123, 4, 0x174a},
{20700211, 0, 0x0b4a},
{20710131, 8, 0x1a95},
{20720219, 0, 0x0a95},
{20730207, 0, 0x052d},
{20740127, 6, 0x0aad},
{20750215, 0, 0x0ab5},
{20760205, 0, 0x05aa},
{20770124, 4, 0x0ba5},
{20780212, 0, 0x0da5},
{20790202, 0, 0x0d4a},
{20800122, 3, 0x1c95},
{20810209, 0, 0x0c96},
{20820129, 7, 0x194e},
{20830217, 0, 0x0556},
{20840206, 0, 0x0ab5},
{20850126, 5, 0x15b2},
{20860214, 0, 0x06d2},
{20870203, 0, 0x0ea5},
{20880124, 4, 0x0e4a},
{20890210, 0, 0x068b},
{20900130, 8, 0x0c97},
{20910218, 0, 0x04ab},
{20920207, 0, 0x055b},
{20930127, 6, 0x0ad6},
{20940215, 0, 0x0b6a},
{20950205, 0, 0x0752},
{20960125, 4, 0x1725},
{20970212, 0, 0x0b45},
{20980201, 0, 0x0a8b},
{20990121, 2, 0x149b},
{21000209, 0, 0x04ab}
};

static const quint8 kSolarTerms[91][24] = {
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,6,21,5,21,6,22,6,22,8,23,8,24,8,24,9,24,8,23,8,22},
{6,21,5,19,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,6,21,5,21,6,22,6,22,8,23,8,24,8,23,9,24,8,23,8,22},
{6,21,5,19,5,20,4,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,8,24,8,23,7,22},
{6,20,4,19,6,21,5,21,6,21,6,22,8,23,8,24,8,23,9,24,8,23,8,22},
{6,21,5,19,5,20,4,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,8,23,8,24,8,23,9,24,8,23,8,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,24,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,19,5,20,5,20,5,21,6,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,6,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,9,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,21,5,21,7,22,7,23,7,22,8,23,7,22,7,21},
{5,20,4,18,5,20,4,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,8,24,8,23,7,22},
{6,21,4,19,5,20,4,20,5,20,5,21,7,22,7,23,7,22,8,23,7,22,7,21},
{5,20,4,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,6,21,5,20,6,21,6,22,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,7,22,7,23,7,22,8,23,7,22,7,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,7,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,19,5,20,5,20,5,21,6,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,24,8,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,6,21,6,21,7,23,8,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,18,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,20,5,21,7,22,7,23,7,22,8,23,7,22,7,21},
{5,20,4,18,5,20,4,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,21,6,22,7,22,7,22,7,23,7,22,6,21},
{5,20,3,18,5,20,4,19,5,20,5,21,7,22,7,23,7,22,8,23,7,22,7,21},
{5,20,4,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,6,21,5,20,5,21,6,21,7,23,7,23,8,23,8,23,7,22,7,22},
{6,20,4,19,5,20,4,19,5,20,5,20,6,22,7,22,7,22,7,23,7,21,6,21},
{5,19,3,18,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,7,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,20,5,20,5,21,6,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,20,4,19,5,20,5,20,6,22,7,22,7,22,7,23,7,21,6,21},
{5,19,3,18,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,7,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,20,4,19,5,20,5,20,6,22,7,22,7,22,7,23,7,21,6,21},
{5,19,3,18,5,20,4,19,5,20,5,21,6,22,7,22,7,22,8,23,7,22,6,21},
{5,20,3,18,5,20,4,20,5,21,5,21,7,22,7,23,7,23,8,23,7,22,7,21},
{5,20,4,19,5,20,5,20,5,21,5,21,7,23,7,23,7,23,8,23,7,22,7,22},
{5,20,4,19,5,20,4,19,5,20,5,20,6,22,7,22,7,22,7,22,6,21,6,21}
};

static const char *const kTermNames[24] = {
    "小寒", "大寒", "立春", "雨水", "惊蛰", "春分",
    "清明", "谷雨", "立夏", "小满", "芒种", "夏至",
    "小暑", "大暑", "立秋", "处暑", "白露", "秋分",
    "寒露", "霜降", "立冬", "小雪", "大雪", "冬至"
};

static const char *const kLunarMonths[12] = {
    "正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"
};

static const char *const kLunarDays[30] = {
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"
};

QDate ymdToDate(int ymd) {
    return QDate(ymd / 10000, (ymd / 100) % 100, ymd % 100);
}

QString solarTermForDate(const QDate &date) {
    if (date.year() < 1970 || date.year() > 2060)
        return {};
    const auto &row = kSolarTerms[date.year() - 1970];
    const int idx1 = (date.month() - 1) * 2;
    const int idx2 = idx1 + 1;
    if (date.day() == row[idx1])
        return QString::fromUtf8(kTermNames[idx1]);
    if (date.day() == row[idx2])
        return QString::fromUtf8(kTermNames[idx2]);
    return {};
}

void computeLunar(const QDate &date, int &lunarYear, int &lunarMonth, int &lunarDay, bool &isLeap, bool &isLastDayOfYear) {
    lunarYear = date.year();
    lunarMonth = 1;
    lunarDay = 1;
    isLeap = false;
    isLastDayOfYear = false;
    if (date.year() < 1900 || date.year() > 2100)
        return;

    int idx = date.year() - 1900;
    QDate first = ymdToDate(kLunarYears[idx].firstYmd);
    if (date < first && idx > 0) {
        --idx;
        first = ymdToDate(kLunarYears[idx].firstYmd);
    }
    lunarYear = 1900 + idx;
    int offset = int(first.daysTo(date));
    const int leap = kLunarYears[idx].leapMonth;
    const quint16 mask = kLunarYears[idx].monthMask;
    const int totalMonths = leap > 0 ? 13 : 12;

    int monthIdx = 0;
    for (int i = 0; i < totalMonths; ++i) {
        const int days = (mask & (1 << i)) ? 30 : 29;
        if (offset < days) {
            monthIdx = i;
            lunarDay = offset + 1;
            isLastDayOfYear = (i == totalMonths - 1 && lunarDay == days);
            break;
        }
        offset -= days;
    }

    if (leap > 0) {
        if (monthIdx < leap) {
            lunarMonth = monthIdx + 1;
        } else if (monthIdx == leap) {
            lunarMonth = leap;
            isLeap = true;
        } else {
            lunarMonth = monthIdx;
        }
    } else {
        lunarMonth = monthIdx + 1;
    }
}

bool isMajorSolarFestival(const QString &name) {
    return name == QStringLiteral("元旦") || name == QStringLiteral("劳动节") ||
           name == QStringLiteral("国庆节") || name == QStringLiteral("儿童节") ||
           name == QStringLiteral("教师节");
}
} // namespace

QString AlmanacDay::subtitle() const {
    for (const auto &f : festivals) {
        if (!isMajorSolarFestival(f))
            return f;
    }
    if (statutoryState == 1 && !statutoryName.isEmpty())
        return statutoryName;
    if (!solarTerm.isEmpty())
        return solarTerm;
    for (const auto &f : festivals) {
        if (isMajorSolarFestival(f))
            return f;
    }
    return lunarDay == QStringLiteral("初一") ? lunarMonth : lunarDay;
}

bool AlmanacDay::isHighlight() const {
    if (statutoryState == 1 || !solarTerm.isEmpty() || !festivals.isEmpty())
        return true;
    return false;
}

CalendarAlmanac *CalendarAlmanac::instance() {
    static CalendarAlmanac almanac;
    return &almanac;
}

CalendarAlmanac::CalendarAlmanac(QObject *parent) : QObject(parent) {
    loadBuiltinAndCache();
}

void CalendarAlmanac::reload() {
    statutoryMap.clear();
    cache.clear();
    loadBuiltinAndCache();
    emit changed();
}

void CalendarAlmanac::loadHolidayJsonObject(const QJsonObject &root) {
    for (auto it = root.begin(); it != root.end(); ++it) {
        const auto daysObj = it.value().toObject();
        for (auto dit = daysObj.begin(); dit != daysObj.end(); ++dit) {
            const QDate d = QDate::fromString(dit.key(), Qt::ISODate);
            if (!d.isValid())
                continue;
            const auto entry = dit.value().toObject();
            statutoryMap[d] = StatutoryEntry{entry.value("name").toString(), entry.value("isOffDay").toBool()};
        }
    }
}

void CalendarAlmanac::loadBuiltinAndCache() {
    QFile builtin(":/calendar/holidays_builtin.json");
    if (builtin.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(builtin.readAll());
        if (doc.isObject())
            loadHolidayJsonObject(doc.object());
    }
    const QString cachePath = Paths::data("cache/holidays.json");
    QFile cached(cachePath);
    if (cached.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(cached.readAll());
        if (doc.isObject()) {
            const auto obj = doc.object();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                const QDate d = QDate::fromString(it.key(), Qt::ISODate);
                if (!d.isValid())
                    continue;
                const auto entry = it.value().toObject();
                statutoryMap[d] = StatutoryEntry{entry.value("name").toString(), entry.value("isOffDay").toBool()};
            }
        }
    }
}

AlmanacDay CalendarAlmanac::dayInfo(const QDate &date) const {
    if (!date.isValid())
        return {};
    if (cache.contains(date))
        return cache.value(date);

    AlmanacDay info;
    info.date = date;

    int lYear = 0, lMonth = 1, lDay = 1;
    bool isLeap = false, isLastDay = false;
    computeLunar(date, lYear, lMonth, lDay, isLeap, isLastDay);
    if (lMonth >= 1 && lMonth <= 12 && lDay >= 1 && lDay <= 30) {
        info.lunarMonth = (isLeap ? QStringLiteral("闰") : QString()) + QString::fromUtf8(kLunarMonths[lMonth - 1]) + QStringLiteral("月");
        info.lunarDay = QString::fromUtf8(kLunarDays[lDay - 1]);
    }
    info.solarTerm = solarTermForDate(date);

    if (!isLeap) {
        if (lMonth == 1 && lDay == 1)
            info.festivals << QStringLiteral("春节");
        else if (lMonth == 1 && lDay == 15)
            info.festivals << QStringLiteral("元宵节");
        else if (lMonth == 5 && lDay == 5)
            info.festivals << QStringLiteral("端午节");
        else if (lMonth == 7 && lDay == 7)
            info.festivals << QStringLiteral("七夕");
        else if (lMonth == 8 && lDay == 15)
            info.festivals << QStringLiteral("中秋节");
        else if (lMonth == 9 && lDay == 9)
            info.festivals << QStringLiteral("重阳节");
        else if (lMonth == 12 && lDay == 8)
            info.festivals << QStringLiteral("腊八节");
        else if (isLastDay)
            info.festivals << QStringLiteral("除夕");
    }

    if (date.month() == 1 && date.day() == 1)
        info.festivals << QStringLiteral("元旦");
    else if (date.month() == 5 && date.day() == 1)
        info.festivals << QStringLiteral("劳动节");
    else if (date.month() == 6 && date.day() == 1)
        info.festivals << QStringLiteral("儿童节");
    else if (date.month() == 9 && date.day() == 10)
        info.festivals << QStringLiteral("教师节");
    else if (date.month() == 10 && date.day() == 1)
        info.festivals << QStringLiteral("国庆节");

    if (statutoryMap.contains(date)) {
        const auto s = statutoryMap.value(date);
        info.statutoryName = s.name;
        info.statutoryState = s.isOffDay ? 1 : 2;
    }

    cache.insert(date, info);
    return info;
}

bool CalendarAlmanac::applyCloudAlmanacDays(const QJsonArray &days, bool persist) {
    bool modified = false;
    QJsonObject persisted;
    const QString cachePath = Paths::data("cache/holidays.json");
    if (persist) {
        QFile existing(cachePath);
        if (existing.open(QIODevice::ReadOnly)) {
            const auto doc = QJsonDocument::fromJson(existing.readAll());
            if (doc.isObject())
                persisted = doc.object();
        }
    }

    for (const auto &v : days) {
        const auto obj = v.toObject();
        const QDate d = QDate::fromString(obj.value("date").toString(), Qt::ISODate);
        if (!d.isValid())
            continue;
        const auto st = obj.value("statutory");
        if (st.isObject()) {
            const auto stObj = st.toObject();
            const QString name = stObj.value("name").toString();
            const bool isOffDay = stObj.value("isOffDay").toBool();
            if (!statutoryMap.contains(d) || statutoryMap[d].name != name || statutoryMap[d].isOffDay != isOffDay) {
                statutoryMap[d] = StatutoryEntry{name, isOffDay};
                modified = true;
            }
            if (persist)
                persisted[d.toString(Qt::ISODate)] = QJsonObject{{"name", name}, {"isOffDay", isOffDay}};
        }
    }

    if (persist && !persisted.isEmpty()) {
        QDir().mkpath(QFileInfo(cachePath).absolutePath());
        QSaveFile f(cachePath);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(persisted).toJson(QJsonDocument::Compact));
            f.commit();
        }
    }

    if (modified) {
        cache.clear();
        emit changed();
    }
    return modified;
}

void CalendarAlmanac::ensureYearSynced(int year) {
    if (year < 2000 || year > 2100)
        return;
    if (qApp && qApp->applicationName() != QStringLiteral("Z.T.L"))
        return;
    if (!CloudConnection::enabled() || QSettings().value("cloud/host").toString().trimmed().isEmpty())
        return;
    if (syncedYears.contains(year) || syncingYears.contains(year))
        return;
    syncYearFromCloud(year);
}

void CalendarAlmanac::syncYearFromCloud(int year) {
    if (syncingYears.contains(year))
        return;
    syncingYears.insert(year);
    const QString path = QString("/v1/calendar/almanac?from=%1-01-01&to=%1-12-31").arg(year);
    CloudConnection::instance()->request(path, {}, [this, year](const QJsonObject &res, const QString &err) {
        syncingYears.remove(year);
        if (!err.isEmpty()) {
            static QPointer<QMessageBox> warning;
            if (!warning) {
                warning = new QMessageBox(QMessageBox::Warning, QStringLiteral("黄历加载失败"),
                                          QString(), QMessageBox::Ok, QApplication::activeWindow());
                warning->setAttribute(Qt::WA_DeleteOnClose);
            }
            warning->setText(QStringLiteral("%1 年黄历加载失败，继续显示已有数据：%2").arg(year).arg(err));
            warning->show();
            return;
        }
        syncedYears.insert(year);
        applyCloudAlmanacDays(res.value("days").toArray(), true);
    });
}
