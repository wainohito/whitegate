// Renders a few widgets with the style to a PNG (QT_QPA_PLATFORM=offscreen)
#include <QtWidgets>
int main(int argc, char **argv) {
	QApplication app(argc, argv);
	QWidget w;
	auto *v = new QVBoxLayout(&w);
	auto *tabs = new QTabWidget;
	auto *page = new QWidget;
	auto *pv = new QVBoxLayout(page);
	auto *tree = new QTreeWidget;
	tree->setHeaderLabels({ "プログラム", "通信先", "状態" });
	for (int i = 0; i < 30; i++)
		tree->addTopLevelItem(new QTreeWidgetItem({ QString("firefox-esr %1").arg(i), "example.com", i % 3 ? "許可" : "拒否" }));
	tree->setCurrentItem(tree->topLevelItem(2));
	pv->addWidget(tree);
	auto *h = new QHBoxLayout;
	auto *combo = new QComboBox; combo->addItems({ "普通モード", "厳格モード" });
	h->addWidget(combo);
	h->addWidget(new QCheckBox("通知する")); auto *c2 = new QCheckBox("記録する"); c2->setChecked(true); h->addWidget(c2);
	auto *r1 = new QRadioButton("許可"); r1->setChecked(true); h->addWidget(r1); h->addWidget(new QRadioButton("拒否"));
	pv->addLayout(h);
	auto *le = new QLineEdit("example.org"); pv->addWidget(le);
	tabs->addTab(page, "アプリ"); tabs->addTab(new QWidget, "システム"); tabs->addTab(new QWidget, "いま");
	v->addWidget(tabs);
	auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	v->addWidget(bb);
	auto *g = new QGroupBox("詳細"); auto *gl = new QHBoxLayout(g); gl->addWidget(new QLabel("ラベル")); auto *sb = new QScrollBar(Qt::Horizontal); sb->setRange(0, 100); sb->setValue(30); gl->addWidget(sb);
	auto *d = new QPushButton("無効"); d->setEnabled(false); gl->addWidget(d);
	v->addWidget(g);
	w.resize(560, 480);
	w.show();
	bb->button(QDialogButtonBox::Ok)->setDefault(true);
	QTimer::singleShot(200, [&] { w.grab().save(argv[1]); app.quit(); });
	return app.exec();
}
