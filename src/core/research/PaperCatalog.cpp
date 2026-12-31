#include "PaperCatalog.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace zabot::research {

namespace {

QStringList toStringList(const QJsonArray &arr)
{
    QStringList out;
    for (const QJsonValue &v : arr) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty())
            out.append(s);
    }
    return out;
}

QJsonArray toJsonArray(const QStringList &list)
{
    QJsonArray arr;
    for (const QString &s : list)
        arr.append(s);
    return arr;
}

} // namespace

QJsonObject ResearchPaper::toJson() const
{
    return QJsonObject{
        { QStringLiteral("id"), id },
        { QStringLiteral("title"), title },
        { QStringLiteral("authors"), authors },
        { QStringLiteral("venue"), venue },
        { QStringLiteral("year"), year },
        { QStringLiteral("arxiv_or_doi"), arxivOrDoi },
        { QStringLiteral("domains"), toJsonArray(domains) },
        { QStringLiteral("mechanisms"), toJsonArray(mechanisms) },
        { QStringLiteral("prompt_tactics"), toJsonArray(promptTactics) },
    };
}

ResearchPaper ResearchPaper::fromJson(const QJsonObject &o)
{
    ResearchPaper p;
    p.id = o.value(QStringLiteral("id")).toString().trimmed().toLower();
    p.title = o.value(QStringLiteral("title")).toString().trimmed();
    p.authors = o.value(QStringLiteral("authors")).toString().trimmed();
    p.venue = o.value(QStringLiteral("venue")).toString().trimmed();
    p.year = o.value(QStringLiteral("year")).toInt();
    p.arxivOrDoi = o.value(QStringLiteral("arxiv_or_doi")).toString().trimmed();
    p.domains = toStringList(o.value(QStringLiteral("domains")).toArray());
    p.mechanisms = toStringList(o.value(QStringLiteral("mechanisms")).toArray());
    p.promptTactics = toStringList(o.value(QStringLiteral("prompt_tactics")).toArray());
    return p;
}

QList<ResearchPaper> PaperCatalog::builtinPapers()
{
    return {
        {
            QStringLiteral("funsearch"),
            QStringLiteral("Mathematical discoveries from program search with large language models"),
            QStringLiteral("Bernardino Romera-Paredes, Mohammadamin Barekatain, Alexander Novikov, Matej Balog, M. Pawan Kumar, Emilien Dupont, Francisco J. R. Ruiz, Jordan S. Ellenberg, Pengming Wang, Omar Fawzi, Pushmeet Kohli, Alhussein Fawzi"),
            QStringLiteral("Nature 625"),
            2024,
            QStringLiteral("doi:10.1038/s41586-023-06924-6"),
            { QStringLiteral("math"), QStringLiteral("algorithms"), QStringLiteral("crypto"), QStringLiteral("general") },
            { QStringLiteral("evolutionary_islands"), QStringLiteral("best_shot_prompting"), QStringLiteral("weak_island_reset") },
            {
                QStringLiteral("FunSearch (Nature 2024): evolua funcoes compactas e interpretaveis (ex.: funcoes de prioridade) em vez de tabelas fixas; combine ideias de elites anteriores para gerar mutacoes melhores."),
                QStringLiteral("Use ilhas evolutivas independentes para preservar diversidade; se uma ilha estagnar, reinicie a partir da melhor elite comprovada explorando outra familia algoritmica."),
            },
        },
        {
            QStringLiteral("alphaevolve"),
            QStringLiteral("AlphaEvolve: A coding agent for scientific and algorithmic discovery"),
            QStringLiteral("Alexander Novikov, Ngân Vũ, Marvin Eisenberger, Emilien Dupont, Po-Sen Huang, Adam Zsolt Wagner, Sergey Shirobokov, Borislav Kozlovskii, Francisco J. R. Ruiz, Abbas Mehrabian, M. Pawan Kumar, Abigail See, Swarat Chaudhuri, George Holland, Alex Davies, Sebastian Nowozin, Pushmeet Kohli, Matej Balog"),
            QStringLiteral("arXiv (Google DeepMind)"),
            2025,
            QStringLiteral("arXiv:2506.13131"),
            { QStringLiteral("math"), QStringLiteral("ai"), QStringLiteral("crypto"), QStringLiteral("algorithms"), QStringLiteral("general") },
            { QStringLiteral("map_elites_archive"), QStringLiteral("cascade_evaluation"), QStringLiteral("llm_ensemble"), QStringLiteral("failure_aware_prompting") },
            {
                QStringLiteral("AlphaEvolve (2025): proponha edicoes estruturais inteiras e mensuraveis; aproveite o arquivo MAP-Elites para combinar solucoes simples e rapidas com solucoes mais sofisticas."),
                QStringLiteral("Avaliacao em cascata: garanta primeiro corretude nos testes rapidos (Estagio 1), depois melhore a metrica (Estagio 2) e valide contra contraprova adversarial/out-of-sample (Estagio 3)."),
                QStringLiteral("Nunca repita atalhos ou erros registrados nas falhas de contraprova anteriores."),
            },
        },
        {
            QStringLiteral("alphatensor"),
            QStringLiteral("Discovering faster matrix multiplication algorithms with reinforcement learning"),
            QStringLiteral("Alhussein Fawzi, Matej Balog, Aja Huang, Thomas Hubert, Bernardino Romera-Paredes, Mohammadamin Barekatain, Alexander Novikov, Francisco J. R. Ruiz, Julian Schrittwieser, Grzegorz Swirszcz, David Silver, Demis Hassabis, Pushmeet Kohli"),
            QStringLiteral("Nature 610"),
            2022,
            QStringLiteral("doi:10.1038/s41586-022-05172-4"),
            { QStringLiteral("math"), QStringLiteral("ai"), QStringLiteral("algorithms") },
            { QStringLiteral("low_rank_tensor_decomposition"), QStringLiteral("exact_algebraic_identity"), QStringLiteral("bilinear_search") },
            {
                QStringLiteral("AlphaTensor (Nature 2022): formule o problema como decomposicao tensorial bilinear exata ou simetria algebrica; reduza multiplicacoes/rank eliminando redundancias por fatoracao (ex.: Laderman, Strassen, mudanca de base)."),
                QStringLiteral("Verifique a identidade exata de todos os coeficientes (sem aproximacao numerica) em inteiros exatos."),
            },
        },
        {
            QStringLiteral("alphadev"),
            QStringLiteral("Faster sorting algorithms discovered using deep reinforcement learning"),
            QStringLiteral("Daniel J. Mankowitz, Andrea Michi, Anton Zhernov, Marco Gelmi, Marco Selvi, Cosmin Paduraru, Edouard Leurent, Shariq Iqbal, Jean-Baptiste Lespiau, Alex Ahern, Thomas Köppe, Kevin Millikin, Stephen Gaffney, Sophie Elster, Jackson Broshear, Chris Gamble, Kieran Milan, Robert Tung, Minjae Hwang, Taylan Cemgil, Mohammadamin Barekatain, Yujia Li, Amol Mandhane, Thomas Hubert, Julian Schrittwieser, Demis Hassabis, Pushmeet Kohli, Martin Riedmiller, Oriol Vinyals, David Silver"),
            QStringLiteral("Nature 618"),
            2023,
            QStringLiteral("doi:10.1038/s41586-023-06004-9"),
            { QStringLiteral("algorithms"), QStringLiteral("math"), QStringLiteral("crypto") },
            { QStringLiteral("minimal_instruction_kernels"), QStringLiteral("exhaustive_boundary_verification"), QStringLiteral("branchless_symmetry") },
            {
                QStringLiteral("AlphaDev (Nature 2023): combine bases otimas conhecidas para n pequeno (Knuth/Green/Van Voorhis) com recursao odd-even merge ou Bose-Nelson; elimine comparadores redundantes de forma construtiva."),
                QStringLiteral("Nos workers faca apenas checagens rapidas aleatorias (sem busca exaustiva 0-1 nem forca bruta lenta); a verificacao exaustiva de Knuth roda no Estagio 3 do Zabot."),
            },
        },
        {
            QStringLiteral("alphazero"),
            QStringLiteral("A general reinforcement learning algorithm that masters chess, shogi, and Go through self-play"),
            QStringLiteral("David Silver, Thomas Hubert, Julian Schrittwieser, Ioannis Antonoglou, Matthew Lai, Arthur Guez, Marc Lanctot, Laurent Sifre, Dharshan Kumaran, Thore Graepel, Timothy Lillicrap, Karen Simonyan, Demis Hassabis"),
            QStringLiteral("Science 362"),
            2018,
            QStringLiteral("doi:10.1126/science.aar6404"),
            { QStringLiteral("math"), QStringLiteral("ai"), QStringLiteral("algorithms"), QStringLiteral("general") },
            { QStringLiteral("self_play_curriculum"), QStringLiteral("tree_search_verification"), QStringLiteral("symmetry_augmentation") },
            {
                QStringLiteral("AlphaZero (Science 2018): trate o melhor candidato comprovado como adversario/self-play — gere variacoes, jogue contra a melhor versao e promova apenas o que vence a verificacao e a contraprova."),
                QStringLiteral("Explore simetrias e transformacoes equivalentes do problema para diversidade barata antes de buscar heuristicas mais complexas."),
            },
        },
        {
            QStringLiteral("alphageometry2"),
            QStringLiteral("Gold-medalist Performance in Solving Olympiad Geometry with AlphaGeometry2"),
            QStringLiteral("Yuri Chervonyi, Trieu H. Trinh, Miroslav Olšák, Xiaomeng Yang, Hoang Nguyen, Marcelo Menegali, Junehyuk Jung, Vikas Verma, Quoc V. Le, Thang Luong"),
            QStringLiteral("arXiv (Google DeepMind)"),
            2025,
            QStringLiteral("arXiv:2502.03544"),
            { QStringLiteral("math"), QStringLiteral("ai"), QStringLiteral("algorithms"), QStringLiteral("general") },
            { QStringLiteral("neuro_symbolic_deduction"), QStringLiteral("skest_knowledge_sharing") },
            {
                QStringLiteral("AlphaGeometry 2 (2025): combine proposta criativa com deducao simbolica/invariantes exatos. Compartilhe lemas e padroes comprovados entre ilhas (SKEST) para acelerar ramos paralelos."),
            },
        },
        {
            QStringLiteral("alphaproof"),
            QStringLiteral("Olympiad-level formal mathematical reasoning with reinforcement learning"),
            QStringLiteral("Thomas Hubert, Rishi Mehta, Laurent Sartran, Miklós Z. Horváth, Goran Žužić, Eric Wieser, Aja Huang, Julian Schrittwieser, Yannick Schroecker, Hussain Masoom, Ottavia Bertolli, Tom Zahavy, Amol Mandhane, Jessica Yung, Iuliya Beloshapka, Borja Ibarz, Vivek Veeriah, Lei Yu, Oliver Nash, Paul Lezeau, Salvatore Mercuri, Calle Sönne, Bhavik Mehta, Alex Davies, Daniel Zheng, Fabian Pedregosa, Yin Li, Ingrid von Glehn, Mark Rowland, Samuel Albanie, Ameya Velingker, Simon Schmitt, Edward Lockhart, Edward Hughes, Henryk Michalewski, Nicolas Sonnerat, Demis Hassabis, Pushmeet Kohli, David Silver"),
            QStringLiteral("Nature"),
            2025,
            QStringLiteral("doi:10.1038/s41586-025-09833-y"),
            { QStringLiteral("math"), QStringLiteral("crypto"), QStringLiteral("algorithms") },
            { QStringLiteral("formal_verifier_feedback"), QStringLiteral("test_time_proof_search") },
            {
                QStringLiteral("AlphaProof (Nature 2025): trate o verificador formal e a contraprova como um oraculo matematico rigoroso. Derive propriedades estruturais (ex.: inversao em GF(2^8) + transformacao afim para S-boxes, bijectividade, DDT/LAT) em vez de forca bruta ou tabelas copiadas."),
            },
        },
        {
            QStringLiteral("score"),
            QStringLiteral("Training Language Models to Self-Correct via Reinforcement Learning (SCoRe)"),
            QStringLiteral("Aviral Kumar, Vincent Zhuang, Rishabh Agarwal, Yi Su, John D Co-Reyes, Avi Singh, Kate Baumli, Shariq Iqbal, Colton Bishop, Rebecca Roelofs, Lei M Zhang, Kay McKinney, Disha Shrivastava, Cosmin Paduraru, George Tucker, Doina Precup, Feryal Behbahani, Aleksandra Faust"),
            QStringLiteral("arXiv (Google DeepMind)"),
            2024,
            QStringLiteral("arXiv:2409.12917"),
            { QStringLiteral("ai"), QStringLiteral("crypto"), QStringLiteral("math"), QStringLiteral("general") },
            { QStringLiteral("multi_turn_self_correction"), QStringLiteral("diversity_preserving_refinement") },
            {
                QStringLiteral("SCoRe (2024): ao corrigir uma tentativa anterior que falhou ou estagnou, faca uma mudanca substantiva guiada pelo erro concreto da contraprova — nao fique repetindo pequenas perturbacoes da mesma estrategia fracassada."),
            },
        },
    };
}

QString PaperCatalog::normalizeDomain(const QString &domain)
{
    const QString d = domain.trimmed().toLower();
    if (d == QLatin1String("math") || d == QLatin1String("mathematics") || d == QLatin1String("matematica"))
        return QStringLiteral("math");
    if (d == QLatin1String("ai") || d == QLatin1String("ml") || d == QLatin1String("ia"))
        return QStringLiteral("ai");
    if (d == QLatin1String("crypto") || d == QLatin1String("cryptography") || d == QLatin1String("criptografia"))
        return QStringLiteral("crypto");
    if (d == QLatin1String("algorithms") || d == QLatin1String("algo") || d == QLatin1String("algoritmos"))
        return QStringLiteral("algorithms");
    return QStringLiteral("general");
}

QList<ResearchPaper> PaperCatalog::filterByDomain(const QList<ResearchPaper> &papers, const QString &domain)
{
    const QString norm = normalizeDomain(domain);
    if (norm == QLatin1String("general"))
        return papers;
    QList<ResearchPaper> out;
    for (const ResearchPaper &p : papers) {
        if (p.domains.contains(norm) || p.domains.contains(QStringLiteral("general")))
            out.append(p);
    }
    return out.isEmpty() ? papers : out;
}

QStringList PaperCatalog::unknownPaperIds(const QList<ResearchPaper> &catalog,
                                          const QStringList &ids)
{
    QSet<QString> known;
    for (const ResearchPaper &p : catalog)
        known.insert(p.id.trimmed().toLower());
    QStringList unknown;
    for (const QString &raw : ids) {
        const QString id = raw.trimmed().toLower();
        if (!id.isEmpty() && !known.contains(id) && !unknown.contains(id))
            unknown.append(id);
    }
    return unknown;
}

QList<ResearchPaper> PaperCatalog::selectPapers(const QList<ResearchPaper> &catalog,
                                                const QStringList &ids,
                                                const QString &domain)
{
    QStringList wanted;
    for (const QString &raw : ids) {
        const QString id = raw.trimmed().toLower();
        if (!id.isEmpty() && !wanted.contains(id))
            wanted.append(id);
    }
    if (wanted.isEmpty())
        return filterByDomain(catalog, domain);

    QList<ResearchPaper> out;
    for (const QString &id : std::as_const(wanted)) {
        for (const ResearchPaper &p : catalog) {
            if (p.id.toLower() == id) {
                out.append(p);
                break;
            }
        }
    }
    return out;
}

QList<ResearchPaper> PaperCatalog::loadCustomPapers(const QString &jsonPath, QString *error)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Nao foi possivel ler o catalogo de papers: %1").arg(jsonPath);
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("JSON invalido em %1: %2").arg(jsonPath, pe.errorString());
        return {};
    }
    QJsonArray arr;
    if (doc.isArray())
        arr = doc.array();
    else if (doc.isObject())
        arr = doc.object().value(QStringLiteral("papers")).toArray();
    QList<ResearchPaper> out;
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        ResearchPaper p = ResearchPaper::fromJson(v.toObject());
        if (!p.id.isEmpty() && !p.title.isEmpty())
            out.append(p);
    }
    return out;
}

QString PaperCatalog::renderPromptSection(const QList<ResearchPaper> &papers, const QString &domain)
{
    const QString norm = normalizeDomain(domain);
    QString s = QStringLiteral("## Base cientifica ativa (Google DeepMind — dominio: `%1`)\n").arg(norm);
    s += QStringLiteral("Aplique os mecanismos abaixo na geracao de hipoteses, sempre respeitando a verificacao e a contraprova:\n\n");
    for (const ResearchPaper &p : papers) {
        s += QStringLiteral("- **%1** (`%2`, %3, %4, `%5`)\n")
                 .arg(p.title, p.id, p.venue)
                 .arg(p.year)
                 .arg(p.arxivOrDoi);
        for (const QString &tactic : p.promptTactics)
            s += QStringLiteral("  - %1\n").arg(tactic);
    }
    return s;
}

} // namespace zabot::research
