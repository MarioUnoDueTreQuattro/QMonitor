#include "samplehistory.h"

SampleHistory::SampleHistory(int seriesCount, QObject *parent)
    : QObject(parent),
      m_series(seriesCount),
      m_maxSamples(64)
{
}

void SampleHistory::addSample(const QVector<qint64> &values)
{
    if (values.size() != m_series.size())
        return;   // wrong number of values: ignore instead of corrupting the history
    for (int i = 0; i < m_series.size(); ++i)
        m_series[i].append(values.at(i));
    trimToMaxSamples();
    emit historyChanged();
}

void SampleHistory::clear()
{
    for (int i = 0; i < m_series.size(); ++i)
        m_series[i].clear();
    emit historyChanged();
}

void SampleHistory::setMaxSamples(int newMaxSamples)
{
    if (newMaxSamples < 1)
        return;
    m_maxSamples = newMaxSamples;
    trimToMaxSamples();
}

void SampleHistory::trimToMaxSamples()
{
    // All series always have the same length
    for (int i = 0; i < m_series.size(); ++i)
    {
        int excess = m_series.at(i).size() - m_maxSamples;
        if (excess > 0)
            m_series[i].remove(0, excess);
    }
}

QString SampleHistory::historyName() const
{
    return m_historyName;
}

void SampleHistory::setHistoryName(const QString &newHistoryName)
{
    m_historyName = newHistoryName;
}

int SampleHistory::minimumLevel() const
{
    return m_minimumLevel;
}

void SampleHistory::setMinimumLevel(int newMinimumLevel)
{
    m_minimumLevel = newMinimumLevel;
}

int SampleHistory::seriesCount() const
{
    return m_series.size();
}

int SampleHistory::sampleCount() const
{
    return m_series.isEmpty() ? 0 : m_series.at(0).size();
}

qint64 SampleHistory::valueAt(int seriesIndex, int sampleIndex) const
{
    return m_series.at(seriesIndex).at(sampleIndex);
}

qint64 SampleHistory::latestValue(int seriesIndex) const
{
    return m_series.at(seriesIndex).at(sampleCount() - 1);
}

qint64 SampleHistory::maxValueInLast(int visibleSamples, qint64 minimumValue) const
{
    qint64 highestValue = minimumValue;
    // Explicit template argument: qMax needs both arguments of the same type,
    // and sampleCount() may return qsizetype while 0 is an int
    const qsizetype firstIndex = qMax<qsizetype>(0, sampleCount() - visibleSamples);
    for (qsizetype s = 0; s < m_series.size(); ++s)
    {
        const QVector<qint64> &series = m_series.at(s);
        for (qsizetype i = firstIndex; i < series.size(); ++i)
            highestValue = qMax(highestValue, series.at(i));
    }
    return highestValue;
}

/*
qint64 SampleHistory::maxValueInLast(int visibleSamples, qint64 minimumValue) const
{
    qint64 maxValue = minimumValue;
    int firstIndex = qMax(0, sampleCount() - visibleSamples);
    for (int s = 0; s < m_series.size(); ++s)
    {
        for (int i = firstIndex; i < m_series.at(s).size(); ++i)
            maxValue = qMax(maxValue, m_series.at(s).at(i));
    }
    return maxValue;
}

qint64 SampleHistory::maxValue() const
{
    qint64 maxValue = 0;
    for (int s = 0; s < m_series.size(); ++s)
    {
        const QVector<qint64> &series = m_series.at(s);
        for (int i = 0; i < series.size(); ++i)
            maxValue = qMax(maxValue, series.at(i));
    }
    return maxValue;
}
*/
qint64 SampleHistory::maxValue() const
{
    qint64 highestValue = 0;
    for (qsizetype s = 0; s < m_series.size(); ++s)
        highestValue = qMax(highestValue, maxValue(static_cast<int>(s)));
    return highestValue;
}

qint64 SampleHistory::maxValue(int seriesIndex) const
{
    qint64 highestValue = 0;
    const QVector<qint64> &series = seriesData(seriesIndex);
    for (qsizetype i = 0; i < series.size(); ++i)
        highestValue = qMax(highestValue, series.at(i));
    return highestValue;
}

qint64 SampleHistory::averageValue(int seriesIndex) const
{
    const QVector<qint64> &series = seriesData(seriesIndex);
    if (series.isEmpty()) return 0;
    qint64 sum = 0;
    for (qsizetype i = 0; i < series.size(); ++i) sum += series.at(i);
    // Integer division, same behavior as the old implementation
    return sum / series.size();
}