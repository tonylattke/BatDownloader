#include "PackageView.h"

#include "ProgressDelegate.h"
#include "core/PackageModel.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QTreeView>
#include <QVBoxLayout>

PackageView::PackageView(PackageModel *model, const QString &settingsKey, const QList<int> &hiddenByDefault, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
    , m_settingsKey(settingsKey)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_proxy = new QSortFilterProxyModel(this);
    m_proxy->setSourceModel(model);
    m_proxy->setRecursiveFilteringEnabled(true);
    m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->setFilterKeyColumn(PackageModel::Name);

    m_tree = new QTreeView(this);
    m_tree->setModel(m_proxy);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setItemDelegateForColumn(PackageModel::Progress, new ProgressDelegate(m_tree));
    m_tree->installEventFilter(this);
    layout->addWidget(m_tree);

    QHeaderView *header = m_tree->header();
    header->setStretchLastSection(false);
    header->setSectionsMovable(true);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    const QByteArray state = QSettings().value(QStringLiteral("ui/%1Header").arg(settingsKey)).toByteArray();
    if (state.isEmpty() || !header->restoreState(state)) {
        header->resizeSection(PackageModel::Name, 380);
        header->resizeSection(PackageModel::Size, 110);
        header->resizeSection(PackageModel::Host, 120);
        header->resizeSection(PackageModel::Connection, 70);
        header->resizeSection(PackageModel::Status, 300);
        header->resizeSection(PackageModel::Speed, 90);
        header->resizeSection(PackageModel::Remaining, 80);
        header->resizeSection(PackageModel::Done, 110);
        header->resizeSection(PackageModel::Progress, 120);
        header->resizeSection(PackageModel::SaveTo, 220);
        header->resizeSection(PackageModel::Avail, 120);
        for (int c : hiddenByDefault)
            header->hideSection(c);
    }
    connect(header, &QHeaderView::customContextMenuRequested, this, [this, header](const QPoint &pos) {
        QMenu menu(this);
        for (int c = 0; c < PackageModel::ColumnCount; ++c) {
            QAction *a = menu.addAction(m_model->headerData(c, Qt::Horizontal).toString());
            a->setCheckable(true);
            a->setChecked(!header->isSectionHidden(c));
            a->setEnabled(c != PackageModel::Name);
            connect(a, &QAction::toggled, this, [this, header, c](bool on) {
                header->setSectionHidden(c, !on);
                saveHeader();
            });
        }
        menu.exec(header->mapToGlobal(pos));
    });
    connect(header, &QHeaderView::sectionResized, this, [this] { saveHeader(); });
    connect(header, &QHeaderView::sectionMoved, this, [this] { saveHeader(); });

    connect(m_tree, &QTreeView::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (!m_menuBuilder)
            return;
        // Clic derecho fuera de la selección: se selecciona lo que hay debajo
        const QModelIndex under = m_tree->indexAt(pos);
        if (under.isValid() && !m_tree->selectionModel()->isSelected(under))
            m_tree->selectionModel()->select(under, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QMenu menu(this);
        m_menuBuilder(&menu);
        if (!menu.isEmpty())
            menu.exec(m_tree->viewport()->mapToGlobal(pos));
    });
    connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) {
        if (DownloadLink *l = m_model->linkAt(m_proxy->mapToSource(index)))
            Q_EMIT linkActivated(l);
    });
    connect(m_tree, &QTreeView::expanded, this, [this](const QModelIndex &index) {
        if (FilePackage *p = m_model->packageAt(m_proxy->mapToSource(index)))
            p->expanded = true;
    });
    connect(m_tree, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
        if (FilePackage *p = m_model->packageAt(m_proxy->mapToSource(index)))
            p->expanded = false;
    });
    connect(m_proxy, &QAbstractItemModel::modelReset, this, &PackageView::restoreExpansion);
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &parent) {
        if (!parent.isValid())
            restoreExpansion();
    });
    restoreExpansion();
}

PackageView::~PackageView()
{
    saveHeader();
}

void PackageView::saveHeader() const
{
    QSettings().setValue(QStringLiteral("ui/%1Header").arg(m_settingsKey), m_tree->header()->saveState());
}

void PackageView::restoreExpansion()
{
    for (int row = 0; row < m_proxy->rowCount(); ++row) {
        const QModelIndex index = m_proxy->index(row, 0);
        FilePackage *p = m_model->packageAt(m_proxy->mapToSource(index));
        if (p && p->expanded != m_tree->isExpanded(index))
            m_tree->setExpanded(index, p->expanded);
    }
}

void PackageView::setFilter(const QString &text)
{
    m_proxy->setFilterFixedString(text);
    if (!text.isEmpty())
        m_tree->expandAll();
    else
        restoreExpansion();
}

QList<DownloadLink *> PackageView::selectedLinks() const
{
    QList<DownloadLink *> out;
    for (const QModelIndex &proxyIndex : m_tree->selectionModel()->selectedRows()) {
        const QModelIndex index = m_proxy->mapToSource(proxyIndex);
        if (DownloadLink *l = m_model->linkAt(index)) {
            if (!out.contains(l))
                out << l;
        } else if (FilePackage *p = m_model->packageAt(index)) {
            for (DownloadLink *child : std::as_const(p->links))
                if (!out.contains(child))
                    out << child;
        }
    }
    return out;
}

QList<DownloadLink *> PackageView::directlySelectedLinks() const
{
    QList<DownloadLink *> out;
    for (const QModelIndex &proxyIndex : m_tree->selectionModel()->selectedRows())
        if (DownloadLink *l = m_model->linkAt(m_proxy->mapToSource(proxyIndex)))
            out << l;
    return out;
}

QList<FilePackage *> PackageView::selectedPackages() const
{
    QList<FilePackage *> out;
    for (const QModelIndex &proxyIndex : m_tree->selectionModel()->selectedRows()) {
        const QModelIndex index = m_proxy->mapToSource(proxyIndex);
        if (!m_model->linkAt(index))
            if (FilePackage *p = m_model->packageAt(index))
                out << p;
    }
    return out;
}

QList<FilePackage *> PackageView::touchedPackages() const
{
    QList<FilePackage *> out;
    for (const QModelIndex &proxyIndex : m_tree->selectionModel()->selectedRows())
        if (FilePackage *p = m_model->packageAt(m_proxy->mapToSource(proxyIndex)))
            if (!out.contains(p))
                out << p;
    return out;
}

bool PackageView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_tree && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        // Mientras se edita un nombre, Supr la recibe el editor (otro widget), no el árbol
        if (key->key() == Qt::Key_Delete) {
            Q_EMIT deletePressed();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
