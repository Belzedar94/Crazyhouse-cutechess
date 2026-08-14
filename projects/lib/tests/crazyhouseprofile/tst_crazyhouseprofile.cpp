/*
    This file is part of Cute Chess.
    Copyright (C) 2026 Cute Chess authors

    Cute Chess is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Cute Chess is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Cute Chess.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <QtTest/QtTest>

#include <board/board.h>
#include <board/boardfactory.h>
#include <board/result.h>


class tst_CrazyhouseProfile: public QObject
{
	Q_OBJECT

	private slots:
		void canonicalFen_data() const;
		void canonicalFen();
		void slashPocketIngress_data() const;
		void slashPocketIngress();
		void invalidFenIsAtomic_data() const;
		void invalidFenIsAtomic();
		void orthodoxAutomaticDrawsAreDisabled_data() const;
		void orthodoxAutomaticDrawsAreDisabled();
		void threefoldIsNotAutomatic();
		void fivefoldIsAutomatic();
		void timeoutAlwaysHasWinningMaterial();

	private:
		static Chess::Board* newBoard();
		static void play(Chess::Board* board, const QStringList& moves);
};


Chess::Board* tst_CrazyhouseProfile::newBoard()
{
	Chess::Board* board = Chess::BoardFactory::create("crazyhouse");
	Q_ASSERT(board != nullptr);
	return board;
}

void tst_CrazyhouseProfile::play(Chess::Board* board, const QStringList& moves)
{
	for (const QString& text: moves)
	{
		const Chess::Move move = board->moveFromString(text);
		QVERIFY2(!move.isNull(), qPrintable(QString("unparsed move: %1").arg(text)));
		QVERIFY2(board->isLegalMove(move), qPrintable(QString("illegal move: %1").arg(text)));
		board->makeMove(move);
	}
}

void tst_CrazyhouseProfile::canonicalFen_data() const
{
	QTest::addColumn<QString>("input");
	QTest::addColumn<QString>("canonical");

	QTest::newRow("empty bracket pocket")
		<< "7k/8/8/8/8/8/8/K7[] w - - 0 1"
		<< "7k/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("ordered pockets")
		<< "7k/8/8/8/8/8/8/K7[qNPPnR] w - - 0 1"
		<< "7k/8/8/8/8/8/8/K7[PPNRnq] w - - 0 1";
	QTest::newRow("promoted provenance")
		<< "7k/8/8/8/8/8/Q~7/K7[] w - - 0 1"
		<< "7k/8/8/8/8/8/Q~7/K7[] w - - 0 1";
}

void tst_CrazyhouseProfile::canonicalFen()
{
	QFETCH(QString, input);
	QFETCH(QString, canonical);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(input));
	QCOMPARE(board->fenString(), canonical);
}

void tst_CrazyhouseProfile::slashPocketIngress_data() const
{
	QTest::addColumn<QString>("input");
	QTest::addColumn<QString>("canonical");

	QTest::newRow("empty slash pocket")
		<< "7k/8/8/8/8/8/8/K7/ w - - 0 1"
		<< "7k/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("nonempty slash pocket")
		<< "r3k2r/8/8/3pP3/8/2N~5/8/R3K2R/PNq w KQkq d6 0 42"
		<< "r3k2r/8/8/3pP3/8/2N~5/8/R3K2R[PNq] w KQkq d6 0 42";
}

void tst_CrazyhouseProfile::slashPocketIngress()
{
	QFETCH(QString, input);
	QFETCH(QString, canonical);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(input));
	QCOMPARE(board->fenString(), canonical);
}

void tst_CrazyhouseProfile::invalidFenIsAtomic_data() const
{
	QTest::addColumn<QString>("invalid");

	QTest::newRow("unterminated pocket") << "7k/8/8/8/8/8/8/K7[P w - - 0 1";
	QTest::newRow("trailing pocket text") << "7k/8/8/8/8/8/8/K7[P]x w - - 0 1";
	QTest::newRow("double close") << "7k/8/8/8/8/8/8/K7[P]] w - - 0 1";
	QTest::newRow("missing pocket") << "7k/8/8/8/8/8/8/K7 w - - 0 1";
	QTest::newRow("dash empty pocket") << "7k/8/8/8/8/8/8/K7[-] w - - 0 1";
	QTest::newRow("pocket king") << "7k/8/8/8/8/8/8/K7[K] w - - 0 1";
	QTest::newRow("promoted pocket role") << "7k/8/8/8/8/8/8/K7[N~] w - - 0 1";
	QTest::newRow("numeric pocket") << "7k/8/8/8/8/8/8/K7[2P] w - - 0 1";
}

void tst_CrazyhouseProfile::invalidFenIsAtomic()
{
	QFETCH(QString, invalid);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("7k/8/8/8/8/8/8/K7[Q] w - - 0 1"));
	const QString beforeFen = board->fenString();
	const quint64 beforeKey = board->key();
	const QVector<Chess::Move> beforeMoves = board->legalMoves();
	const Chess::Result beforeResult = board->result();

	const bool accepted = board->setFenString(invalid);
	const bool unchanged = board->fenString() == beforeFen
		&& board->key() == beforeKey
		&& board->legalMoves() == beforeMoves
		&& board->result() == beforeResult;
	QVERIFY2(!accepted && unchanged,
		qPrintable(QString("accepted=%1 unchanged=%2").arg(accepted).arg(unchanged)));
}

void tst_CrazyhouseProfile::orthodoxAutomaticDrawsAreDisabled_data() const
{
	QTest::addColumn<QString>("fen");

	QTest::newRow("kings only") << "7k/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("fifty move counter") << "7k/8/8/8/8/8/8/K6R[] w - - 100 1";
	QTest::newRow("seventy-five move counter") << "7k/8/8/8/8/8/8/K6R[] w - - 150 1";
}

void tst_CrazyhouseProfile::orthodoxAutomaticDrawsAreDisabled()
{
	QFETCH(QString, fen);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(fen));
	QVERIFY(board->result().isNone());
}

void tst_CrazyhouseProfile::threefoldIsNotAutomatic()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("1n5k/8/8/8/8/8/8/K5N1[] w - - 0 1"));
	const QStringList cycle = { "g1f3", "b8c6", "f3g1", "c6b8" };
	play(board.data(), cycle);
	play(board.data(), cycle);
	QCOMPARE(board->repeatCount(), 2);
	QVERIFY(board->result().isNone());
}

void tst_CrazyhouseProfile::fivefoldIsAutomatic()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("1n5k/8/8/8/8/8/8/K5N1[] w - - 0 1"));
	const QStringList cycle = { "g1f3", "b8c6", "f3g1", "c6b8" };
	for (int i = 0; i < 4; ++i)
		play(board.data(), cycle);
	QCOMPARE(board->repeatCount(), 4);
	QVERIFY(board->result().isDraw());
}

void tst_CrazyhouseProfile::timeoutAlwaysHasWinningMaterial()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("7k/8/8/8/8/8/8/K7[] w - - 0 1"));
	QVERIFY(board->winPossible(Chess::Side::White));
	QVERIFY(board->winPossible(Chess::Side::Black));
}


QTEST_MAIN(tst_CrazyhouseProfile)
#include "tst_crazyhouseprofile.moc"
