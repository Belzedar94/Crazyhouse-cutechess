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

#include "crazyhouseprofile.h"


namespace CrazyhouseProfile {

const QString& id()
{
	static const QString value = QStringLiteral("LICHESS_CRAZYHOUSE_2026_08_12");
	return value;
}

const QString& sha256()
{
	static const QString value = QStringLiteral(
		"d0602bc32877639f2d9a70741614882512083431b48b9f4e98a88e1067eb4d68");
	return value;
}


const QString& token()
{
	static const QString value = id() + '@' + sha256();
	return value;
}

const QString& variant()
{
	static const QString value = QStringLiteral("crazyhouse");
	return value;
}

bool matches(const QString& candidateId, const QString& candidateSha256)
{
	return candidateId == id() && candidateSha256 == sha256();
}

} // namespace CrazyhouseProfile
