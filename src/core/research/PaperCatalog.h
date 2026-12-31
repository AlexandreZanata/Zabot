#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace zabot::research {

// A curated scientific paper record whose operational discovery mechanisms guide RSI waves (ADR-0028).
struct ResearchPaper {
    QString id;
    QString title;
    QString authors;
    QString venue;
    int year = 0;
    QString arxivOrDoi;
    QStringList domains;       // e.g. math, ai, crypto, algorithms, general
    QStringList mechanisms;    // short technical labels
    QStringList promptTactics; // concrete instructions injected into agent prompts (PT-BR)

    QJsonObject toJson() const;
    static ResearchPaper fromJson(const QJsonObject &o);
};

class PaperCatalog
{
public:
    // Built-in catalog of 8 verified Google DeepMind papers (FunSearch, AlphaEvolve,
    // AlphaTensor, AlphaDev, AlphaZero, AlphaGeometry 2, AlphaProof, SCoRe).
    static QList<ResearchPaper> builtinPapers();

    // Filters papers matching `domain` (empty or "general"/"all" returns all papers).
    static QList<ResearchPaper> filterByDomain(const QList<ResearchPaper> &papers, const QString &domain);

    // Selects papers by explicit IDs (if non-empty) or falls back to domain filtering.
    static QList<ResearchPaper> selectPapers(const QList<ResearchPaper> &catalog,
                                             const QStringList &ids,
                                             const QString &domain);
    // Returns requested IDs absent from `catalog` (normalized, unique, order preserved).
    static QStringList unknownPaperIds(const QList<ResearchPaper> &catalog,
                                       const QStringList &ids);

    // Loads additional custom paper records from a JSON file (array or {"papers": [...]}).
    static QList<ResearchPaper> loadCustomPapers(const QString &jsonPath, QString *error = nullptr);

    // Renders a concise PT-BR instruction block embedding the selected DeepMind tactics.
    static QString renderPromptSection(const QList<ResearchPaper> &papers, const QString &domain);

    // Normalizes domain strings to one of: math, ai, crypto, algorithms, general.
    static QString normalizeDomain(const QString &domain);
};

} // namespace zabot::research
