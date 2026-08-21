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


namespace {

struct BoardSnapshot
{
	QString fen;
	QString startingFen;
	quint64 key;
	Chess::Side side;
	Chess::Side startingSide;
	int plyCount;
	int repeatCount;
	int reversibleMoveCount;
	QStringList whitePieces;
	QStringList blackPieces;
	QVector<int> reserveCounts;
	QVector<Chess::Move> legalMoves;
	Chess::Result result;
};

BoardSnapshot snapshot(Chess::Board* board)
{
	BoardSnapshot state;
	state.fen = board->fenString();
	state.startingFen = board->startingFenString();
	state.key = board->key();
	state.side = board->sideToMove();
	state.startingSide = board->startingSide();
	state.plyCount = board->plyCount();
	state.repeatCount = board->repeatCount();
	state.reversibleMoveCount = board->reversibleMoveCount();
	state.whitePieces = board->pieceList(Chess::Side::White);
	state.blackPieces = board->pieceList(Chess::Side::Black);
	for (int side = Chess::Side::White; side <= Chess::Side::Black; ++side)
		for (int type = 1; type <= 5; ++type)
			state.reserveCounts.append(board->reserveCount(
				Chess::Piece(Chess::Side::Type(side), type)));
	state.legalMoves = board->legalMoves();
	state.result = board->result();
	return state;
}

bool matchesSnapshot(Chess::Board* board, const BoardSnapshot& state)
{
	if (board->fenString() != state.fen
	||  board->startingFenString() != state.startingFen
	||  board->key() != state.key
	||  board->sideToMove() != state.side
	||  board->startingSide() != state.startingSide
	||  board->plyCount() != state.plyCount
	||  board->repeatCount() != state.repeatCount
	||  board->reversibleMoveCount() != state.reversibleMoveCount
	||  board->pieceList(Chess::Side::White) != state.whitePieces
	||  board->pieceList(Chess::Side::Black) != state.blackPieces)
		return false;

	int reserveIndex = 0;
	for (int side = Chess::Side::White; side <= Chess::Side::Black; ++side)
		for (int type = 1; type <= 5; ++type)
			if (board->reserveCount(Chess::Piece(Chess::Side::Type(side), type))
			!=  state.reserveCounts.at(reserveIndex++))
				return false;

	return board->legalMoves() == state.legalMoves
		&& board->result() == state.result;
}

} // anonymous namespace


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
		void successfulFenReplacement();
		void orthodoxAutomaticDrawsAreDisabled_data() const;
		void orthodoxAutomaticDrawsAreDisabled();
		void threefoldIsNotAutomatic();
		void fourfoldIsNotAutomatic();
		void fivefoldIsAutomatic();
		void mateAndStalematePrecedeRepetition_data() const;
		void mateAndStalematePrecedeRepetition();
		void timeoutAlwaysHasWinningMaterial();
		void profileDoesNotLeakToDescendants();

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
	QTest::newRow("all roles and repetitions")
		<< "7k/8/8/8/8/8/8/K7[qrbnpQBRNPP] w - - 0 1"
		<< "7k/8/8/8/8/8/8/K7[PPNBRQpnbrq] w - - 0 1";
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
	QCOMPARE(board->startingFenString(), canonical);

	QScopedPointer<Chess::Board> reparsed(newBoard());
	QVERIFY(reparsed->setFenString(board->fenString()));
	QCOMPARE(reparsed->fenString(), board->fenString());
	QCOMPARE(reparsed->key(), board->key());
	QVERIFY(reparsed->legalMoves() == board->legalMoves());
	QVERIFY(reparsed->result() == board->result());
	for (int side = Chess::Side::White; side <= Chess::Side::Black; ++side)
		for (int type = 1; type <= 5; ++type)
			QCOMPARE(reparsed->reserveCount(Chess::Piece(Chess::Side::Type(side), type)),
				 board->reserveCount(Chess::Piece(Chess::Side::Type(side), type)));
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
	QTest::newRow("duplicate open") << "7k/8/8/8/8/8/8/K7[[P] w - - 0 1";
	QTest::newRow("close before open") << "7k/8/8/8/8/8/8/K7]P[ w - - 0 1";
	QTest::newRow("bracket plus slash pocket") << "7k/8/8/8/8/8/8/K7/P[] w - - 0 1";
	QTest::newRow("ninth board rank") << "7k/8/8/8/8/8/8/K7/8[] w - - 0 1";
	QTest::newRow("slash dash pocket") << "7k/8/8/8/8/8/8/K7/- w - - 0 1";
	QTest::newRow("slash numeric pocket") << "7k/8/8/8/8/8/8/K7/2P w - - 0 1";
	QTest::newRow("slash king pocket") << "7k/8/8/8/8/8/8/K7/K w - - 0 1";
	QTest::newRow("malformed final rank") << "7k/8/8/8/8/8/8/K6[] w - - 0 1";
	QTest::newRow("unknown board symbol") << "7k/8/8/8/8/8/X7/K7[] w - - 0 1";
	QTest::newRow("missing black king") << "8/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("duplicate black king") << "6kk/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("invalid side") << "7k/8/8/8/8/8/8/K7[] x - - 0 1";
	QTest::newRow("invalid castling right") << "r3k2r/8/8/8/8/8/8/R3K2R[] w Z - 0 1";
	QTest::newRow("invalid en passant") << "7k/8/8/8/8/8/8/K7[] w - z9 0 1";
	QTest::newRow("negative halfmove") << "7k/8/8/8/8/8/8/K7[] w - - -1 1";
	QTest::newRow("zero fullmove") << "7k/8/8/8/8/8/8/K7[] w - - 0 0";
	QTest::newRow("illegal opponent check") << "7k/8/8/8/8/8/8/K6R[] w - - 0 1";
}

void tst_CrazyhouseProfile::invalidFenIsAtomic()
{
	QFETCH(QString, invalid);

	QScopedPointer<Chess::Board> board(newBoard());
	QScopedPointer<Chess::Board> control(newBoard());
	const QString seed = "r3k2r/8/8/3pP3/8/2N~5/8/R3K2R[PNq] w KQkq d6 12 42";
	QVERIFY(board->setFenString(seed));
	QVERIFY(control->setFenString(seed));
	const Chess::Move move = board->moveFromString("e5d6");
	QVERIFY(!move.isNull());
	QVERIFY(board->isLegalMove(move));
	board->makeMove(move);
	const BoardSnapshot before = snapshot(board.data());

	const bool accepted = board->setFenString(invalid);
	const bool unchanged = matchesSnapshot(board.data(), before);
	QVERIFY2(!accepted && unchanged,
		qPrintable(QString("accepted=%1 unchanged=%2").arg(accepted).arg(unchanged)));

	board->undoMove();
	QVERIFY2(matchesSnapshot(board.data(), snapshot(control.data())),
		"undo history changed after rejected FEN");
}

void tst_CrazyhouseProfile::successfulFenReplacement()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(
		"r3k2r/8/8/3pP3/8/2N~5/8/R3K2R[PNq] w KQkq d6 12 42"));
	const QStringList moves = { "e5d6", "e8d7" };
	play(board.data(), moves);

	const QString replacement = "1n5k/8/8/8/8/8/8/K5N1[PPq] b - - 37 23";
	QVERIFY(board->setFenString(replacement));
	QCOMPARE(board->fenString(), replacement);
	QCOMPARE(board->startingFenString(), replacement);
	QVERIFY(board->sideToMove() == Chess::Side::Black);
	QCOMPARE(board->plyCount(), 0);
	QCOMPARE(board->repeatCount(), 0);
	QCOMPARE(board->reversibleMoveCount(), 37);

	const BoardSnapshot loaded = snapshot(board.data());
	const Chess::Move move = board->moveFromString("b8c6");
	QVERIFY(!move.isNull());
	QVERIFY(board->isLegalMove(move));
	board->makeMove(move);
	board->undoMove();
	QVERIFY2(matchesSnapshot(board.data(), loaded),
		"make/undo did not restore the successful replacement state");
}

void tst_CrazyhouseProfile::orthodoxAutomaticDrawsAreDisabled_data() const
{
	QTest::addColumn<QString>("fen");

	QTest::newRow("kings only") << "7k/8/8/8/8/8/8/K7[] w - - 0 1";
	QTest::newRow("below fifty move counter") << "7k/8/8/8/8/8/R7/K7[] w - - 99 1";
	QTest::newRow("fifty move counter") << "7k/8/8/8/8/8/R7/K7[] w - - 100 1";
	QTest::newRow("below seventy-five move counter") << "7k/8/8/8/8/8/R7/K7[] w - - 149 1";
	QTest::newRow("seventy-five move counter") << "7k/8/8/8/8/8/R7/K7[] w - - 150 1";
	QTest::newRow("large halfmove counter") << "7k/8/8/8/8/8/R7/K7[] w - - 300 1";
}

void tst_CrazyhouseProfile::orthodoxAutomaticDrawsAreDisabled()
{
	QFETCH(QString, fen);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(fen));
	QVERIFY(board->result().isNone());
}

void tst_CrazyhouseProfile::fourfoldIsNotAutomatic()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("1n5k/8/8/8/8/8/8/K5N1[] w - - 0 1"));
	const QStringList cycle = { "g1f3", "b8c6", "f3g1", "c6b8" };
	for (int i = 0; i < 3; ++i)
		play(board.data(), cycle);
	QCOMPARE(board->repeatCount(), 3);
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

void tst_CrazyhouseProfile::mateAndStalematePrecedeRepetition_data() const
{
	QTest::addColumn<QString>("fen");
	QTest::addColumn<int>("expectedType");
	QTest::addColumn<int>("expectedWinner");

	QTest::newRow("checkmate")
		<< "7k/6Q1/5K2/8/8/8/8/8[] b - - 0 1"
		<< int(Chess::Result::Win) << int(Chess::Side::White);
	QTest::newRow("stalemate")
		<< "7k/5Q2/5K2/8/8/8/8/8[] b - - 0 1"
		<< int(Chess::Result::Draw) << int(Chess::Side::NoSide);
}

void tst_CrazyhouseProfile::mateAndStalematePrecedeRepetition()
{
	QFETCH(QString, fen);
	QFETCH(int, expectedType);
	QFETCH(int, expectedWinner);

	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString(fen));
	const Chess::Result result = board->result();
	QCOMPARE(int(result.type()), expectedType);
	QCOMPARE(int(result.winner()), expectedWinner);
}

void tst_CrazyhouseProfile::timeoutAlwaysHasWinningMaterial()
{
	QScopedPointer<Chess::Board> board(newBoard());
	QVERIFY(board->setFenString("7k/8/8/8/8/8/8/K7[] w - - 0 1"));
	QVERIFY(board->winPossible(Chess::Side::White));
	QVERIFY(board->winPossible(Chess::Side::Black));
}

void tst_CrazyhouseProfile::profileDoesNotLeakToDescendants()
{
	const QString legacyEmpty = "7k/8/8/8/8/8/8/K7[-] w - - 0 1";
	const QString slashEmpty = "7k/8/8/8/8/8/8/K7/ w - - 0 1";
	for (const QString& variant: { QString("loop"), QString("chessgi") })
	{
		QScopedPointer<Chess::Board> board(Chess::BoardFactory::create(variant));
		QVERIFY(board != nullptr);
		QVERIFY(board->setFenString(legacyEmpty));
		QCOMPARE(board->fenString(), legacyEmpty);
		QVERIFY(board->result().isDraw());
		QVERIFY(!board->winPossible(Chess::Side::White));
		QVERIFY(!board->winPossible(Chess::Side::Black));
		QVERIFY(!board->setFenString(slashEmpty));
	}

	QScopedPointer<Chess::Board> standard(Chess::BoardFactory::create("standard"));
	QVERIFY(standard != nullptr);
	const QString chessFen = "r3k2r/8/8/3pP3/8/8/8/R3K2R w KQkq d6 12 42";
	QVERIFY(standard->setFenString(chessFen));
	QCOMPARE(standard->fenString(), chessFen);
}


QTEST_MAIN(tst_CrazyhouseProfile)
#include "tst_crazyhouseprofile.moc"
