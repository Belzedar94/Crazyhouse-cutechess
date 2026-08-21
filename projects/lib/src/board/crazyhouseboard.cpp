/*
    This file is part of Cute Chess.
    Copyright (C) 2008-2018 Cute Chess authors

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

#include "crazyhouseboard.h"
#include "westernzobrist.h"
#include "boardtransition.h"

namespace Chess {

CrazyhouseBoard::CrazyhouseBoard()
	: WesternBoard(new WesternZobrist())
{
	setPieceType(PromotedKnight, tr("promoted knight"), "N~", KnightMovement);
	setPieceType(PromotedBishop, tr("promoted bishop"), "B~", BishopMovement);
	setPieceType(PromotedRook, tr("promoted rook"), "R~", RookMovement);
	setPieceType(PromotedQueen, tr("promoted queen"), "Q~", BishopMovement | RookMovement);
}

Board* CrazyhouseBoard::copy() const
{
	return new CrazyhouseBoard(*this);
}

QList<Piece> CrazyhouseBoard::reservePieceTypes() const
{
	QList<Piece> list;

	for (int i = 0; i < 2; i++)
	{
		for (int type = Pawn; type <= Queen; type++)
			list << Piece(Side::Type(i), type);
	}

	return list;
}

QString CrazyhouseBoard::variant() const
{
	return "crazyhouse";
}

bool CrazyhouseBoard::variantHasDrops() const
{
	return true;
}

QString CrazyhouseBoard::defaultFenString() const
{
	return "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR[] w KQkq - 0 1";
}

bool CrazyhouseBoard::usesFrozenCrazyhouseProfile() const
{
	return variant() == QLatin1String("crazyhouse");
}

bool CrazyhouseBoard::normalizePocketFen(const QString& input,
					 QString* canonical) const
{
	if (canonical == nullptr)
		return false;

	const int separator = input.indexOf(QLatin1Char(' '));
	if (separator < 0)
		return false;

	const QString placement = input.left(separator);
	QString board;
	QString pocket;
	const int open = placement.indexOf(QLatin1Char('['));
	const int close = placement.indexOf(QLatin1Char(']'));

	if (open >= 0 || close >= 0)
	{
		if (open < 0
		||  close < 0
		||  placement.count(QLatin1Char('[')) != 1
		||  placement.count(QLatin1Char(']')) != 1
		||  close != placement.length() - 1
		||  close < open)
			return false;

		board = placement.left(open);
		pocket = placement.mid(open + 1, close - open - 1);
		if (board.count(QLatin1Char('/')) != 7)
			return false;
	}
	else
	{
		if (placement.count(QLatin1Char('/')) != 8)
			return false;
		const int pocketSeparator = placement.lastIndexOf(QLatin1Char('/'));
		board = placement.left(pocketSeparator);
		pocket = placement.mid(pocketSeparator + 1);
		if (board.count(QLatin1Char('/')) != 7)
			return false;
	}

	const QString order = QLatin1String("PNBRQpnbrq");
	for (const QChar symbol: pocket)
	{
		if (!order.contains(symbol))
			return false;
	}

	QString orderedPocket;
	for (const QChar symbol: order)
		orderedPocket.append(QString(pocket.count(symbol), symbol));

	*canonical = board + QLatin1Char('[') + orderedPocket
		     + QLatin1Char(']') + input.mid(separator);
	return true;
}

bool CrazyhouseBoard::vLoadFenString(const QString& fen)
{
	if (!usesFrozenCrazyhouseProfile())
		return Board::vLoadFenString(fen);

	QString canonical;
	if (!normalizePocketFen(fen, &canonical))
		return false;

	CrazyhouseBoard staged;
	if (!staged.setFenStringInPlace(canonical))
		return false;

	initialize();
	WesternBoard::swapFenState(staged);
	return true;
}

QString CrazyhouseBoard::vReserveFenString() const
{
	if (!usesFrozenCrazyhouseProfile())
		return Board::vReserveFenString();

	QString reserve;
	for (int side = Side::White; side <= Side::Black; ++side)
	{
		for (int type = Pawn; type <= Queen; ++type)
		{
			const Piece piece(Side::Type(side), type);
			reserve.append(QString(reserveCount(piece), pieceSymbol(piece).at(0)));
		}
	}
	return reserve;
}

Result CrazyhouseBoard::result()
{
	if (!usesFrozenCrazyhouseProfile())
		return WesternBoard::result();

	if (!canMove())
	{
		if (inCheck(sideToMove()))
		{
			const Side winner = sideToMove().opposite();
			return Result(Result::Win, winner,
				      tr("%1 mates").arg(winner.toString()));
		}
		return Result(Result::Draw, Side::NoSide, tr("Draw by stalemate"));
	}

	if (repeatCount() >= 4)
		return Result(Result::Draw, Side::NoSide,
			      tr("Draw by 5-fold repetition"));

	return Result();
}

bool CrazyhouseBoard::winPossible(Side side) const
{
	if (!usesFrozenCrazyhouseProfile())
		return WesternBoard::winPossible(side);

	Q_UNUSED(side);
	return true;
}

int CrazyhouseBoard::reserveType(int pieceType) const
{
	if (pieceType >= PromotedKnight && pieceType <= PromotedQueen)
		return Pawn;
	return pieceType;
}

int CrazyhouseBoard::normalPieceType(int type)
{
	switch (type)
	{
	case PromotedKnight:
		return Knight;
	case PromotedBishop:
		return Bishop;
	case PromotedRook:
		return Rook;
	case PromotedQueen:
		return Queen;
	default:
		return type;
	}
}

int CrazyhouseBoard::promotedPieceType(int type) const
{
	switch (type)
	{
	case Knight:
		return PromotedKnight;
	case Bishop:
		return PromotedBishop;
	case Rook:
		return PromotedRook;
	case Queen:
		return PromotedQueen;
	default:
		return type;
	}
}

void CrazyhouseBoard::normalizePieces(Piece piece, QVarLengthArray<int>& squares)
{
	if (!piece.isValid())
		return;

	Piece prom(piece.side(), promotedPieceType(piece.type()));
	Piece base(piece.side(), normalPieceType(piece.type()));
	if (base == prom)
		return;

	const int size = arraySize();
	for (int i = 0; i < size; i++)
	{
		if (pieceAt(i) == prom)
		{
			squares.append(i);
			setSquare(i, base);
		}
	}
}

void CrazyhouseBoard::restorePieces(Piece piece, const QVarLengthArray<int>& squares)
{
	if (!piece.isValid() || squares.isEmpty())
		return;

	Piece prom(piece.side(), promotedPieceType(piece.type()));
	for (int i = 0; i < squares.size(); i++)
		setSquare(squares[i], prom);
}

QString CrazyhouseBoard::sanMoveString(const Move& move)
{
	Piece piece(pieceAt(move.sourceSquare()));
	QVarLengthArray<int> squares;

	normalizePieces(piece, squares);
	QString str(WesternBoard::sanMoveString(move));
	restorePieces(piece, squares);

	return str;
}

Move CrazyhouseBoard::moveFromSanString(const QString& str)
{
	if (str.isEmpty())
		return Move();

	Piece piece(pieceFromSymbol(str.at(0)));
	if (piece.isValid())
	{
		piece.setSide(sideToMove());
		QVarLengthArray<int> squares;

		normalizePieces(piece, squares);
		Move move(WesternBoard::moveFromSanString(str));
		restorePieces(piece, squares);

		return move;
	}

	return WesternBoard::moveFromSanString(str);
}

void CrazyhouseBoard::vMakeMove(const Move& move, BoardTransition* transition)
{
	int source = move.sourceSquare();
	int target = move.targetSquare();
	int prom = move.promotion();

	Move tmp(move);
	if (source != 0 && prom != Piece::NoPiece)
		tmp = Move(source, target, promotedPieceType(prom));
	
	int ctype = captureType(move);
	if (ctype != Piece::NoPiece)
	{
		Piece reservePiece(sideToMove(), reserveType(ctype));
		addToReserve(reservePiece);
		if (transition != nullptr)
			transition->addReservePiece(reservePiece);
	}
	else if (source == 0)
		removeFromReserve(Piece(sideToMove(), prom));

	WesternBoard::vMakeMove(tmp, transition);
}

void CrazyhouseBoard::vUndoMove(const Move& move)
{
	int source = move.sourceSquare();
	int target = move.targetSquare();
	int prom = move.promotion();

	Move tmp(move);
	if (source != 0 && prom != Piece::NoPiece)
		tmp = Move(source, target, promotedPieceType(prom));

	WesternBoard::vUndoMove(tmp);

	int ctype = captureType(move);
	if (ctype != Piece::NoPiece)
		removeFromReserve(Piece(sideToMove(), reserveType(ctype)));
	else if (source == 0)
		addToReserve(Piece(sideToMove(), prom));
}

bool CrazyhouseBoard::pawnDropOkOnRank(int rank) const
{
	return rank > 0 && rank < height() - 1;
}

void CrazyhouseBoard::generateMovesForPiece(QVarLengthArray<Move>& moves,
					    int pieceType,
					    int square) const
{
	// Generate drops
	if (square == 0)
	{
		const int size = arraySize();
		for (int i = 0; i < size; i++)
		{
			Piece tmp = pieceAt(i);
			if (!tmp.isEmpty())
				continue;
			if (pieceType == Pawn)
			{
				Square sq(chessSquare(i));
				if (!pawnDropOkOnRank(sq.rank()))
					continue;
			}
			moves.append(Move(0, i, pieceType));
		}
	}
	else
		WesternBoard::generateMovesForPiece(moves, pieceType, square);
}

} // namespace Chess
