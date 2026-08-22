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

#include "crazyhouseconformance.h"

#include <cstdio>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScopedPointer>
#include <QSet>
#include <QSysInfo>

#include <board/board.h>
#include <board/boardfactory.h>
#include <crazyhouseprofile.h>

#include <crazyhouse_build_identity.h>


namespace {

const char* const Schema = "crazyhouse-referee-conformance/v1";
const char* const Operation = "identity-canonical-fen";

enum ExitCode
{
	Success = 0,
	InvalidInvocation = 64,
	InvalidFen = 65,
	InternalError = 70,
	ProfileMismatch = 78
};

struct Request
{
	QString profileId;
	QString profileSha256;
	QString fen;
};

QJsonObject identityObject()
{
	QJsonObject identity;
	identity.insert("clean_root_commit", QStringLiteral(CRAZYHOUSE_CLEAN_ROOT_COMMIT));
	identity.insert("clean_root_tree", QStringLiteral(CRAZYHOUSE_CLEAN_ROOT_TREE));
	identity.insert("candidate_commit", QStringLiteral(CRAZYHOUSE_CANDIDATE_COMMIT));
	identity.insert("candidate_tree", QStringLiteral(CRAZYHOUSE_CANDIDATE_TREE));
	identity.insert("cutechess_version", QStringLiteral(CUTECHESS_VERSION));
	identity.insert("build_configuration", QStringLiteral(CRAZYHOUSE_BUILD_CONFIGURATION));
	identity.insert("compiler_id", QStringLiteral(CRAZYHOUSE_COMPILER_ID));
	identity.insert("compiler_version", QStringLiteral(CRAZYHOUSE_COMPILER_VERSION));
	identity.insert("qt_compile_version", QStringLiteral(QT_VERSION_STR));
	identity.insert("qt_runtime_version", QString::fromLatin1(qVersion()));
	identity.insert("target_system", QStringLiteral(CRAZYHOUSE_TARGET_SYSTEM));
	identity.insert("target_arch", QStringLiteral(CRAZYHOUSE_TARGET_ARCH));
	return identity;
}

bool writeResponse(const QJsonObject& response)
{
	QByteArray bytes = QJsonDocument(response).toJson(QJsonDocument::Compact);
	if (bytes.isEmpty())
		return false;
	bytes.append('\n');
	const size_t written = std::fwrite(bytes.constData(), 1,
		static_cast<size_t>(bytes.size()), stdout);
	return written == static_cast<size_t>(bytes.size()) && std::fflush(stdout) == 0;
}

bool configureResponseStream()
{
#ifdef _WIN32
	return _setmode(_fileno(stdout), _O_BINARY) != -1;
#else
	return true;
#endif
}

int errorResponse(ExitCode exitCode,
		  const QJsonValue& operation,
		  const QString& code,
		  const QString& field)
{
	QJsonObject error;
	error.insert("code", code);
	error.insert("field", field);

	QJsonObject response;
	response.insert("schema", Schema);
	response.insert("status", "error");
	response.insert("operation", operation);
	response.insert("identity", identityObject());
	response.insert("error", error);
	return writeResponse(response) ? exitCode : InternalError;
}

bool isAscii(const QString& value)
{
	for (const QChar character: value)
		if (character.unicode() > 0x7f)
			return false;
	return true;
}

bool parseRequest(const QStringList& arguments,
		  Request* request,
		  QJsonValue* operation,
		  QString* errorField)
{
	if (arguments.isEmpty() || arguments.first() != Operation)
	{
		*operation = QJsonValue(QJsonValue::Null);
		*errorField = "operation";
		return false;
	}
	*operation = QString::fromLatin1(Operation);
	if (arguments.size() != 7)
	{
		*errorField = "arguments";
		return false;
	}

	QSet<QString> seen;
	for (int i = 1; i < arguments.size(); i += 2)
	{
		const QString& option = arguments.at(i);
		const QString& value = arguments.at(i + 1);
		if (value.isEmpty() || seen.contains(option))
		{
			*errorField = "arguments";
			return false;
		}
		seen.insert(option);
		if (option == "--profile-id")
			request->profileId = value;
		else if (option == "--profile-sha256")
			request->profileSha256 = value;
		else if (option == "--fen")
			request->fen = value;
		else
		{
			*errorField = "arguments";
			return false;
		}
	}

	if (request->profileId.isEmpty() || request->profileSha256.isEmpty()
	||  request->fen.isEmpty())
	{
		*errorField = "arguments";
		return false;
	}
	static const QRegularExpression hashPattern(QStringLiteral("^[0-9a-f]{64}$"));
	if (!isAscii(request->profileId)
	||  !hashPattern.match(request->profileSha256).hasMatch())
	{
		*errorField = "profile";
		return false;
	}
	return true;
}

} // anonymous namespace


int runCrazyhouseConformanceV1(const QStringList& arguments)
{
	if (!configureResponseStream())
		return InternalError;

	Request request;
	QJsonValue operation;
	QString errorField;
	if (!parseRequest(arguments, &request, &operation, &errorField))
		return errorResponse(InvalidInvocation, operation,
			"invalid_invocation", errorField);

	if (!CrazyhouseProfile::matches(request.profileId, request.profileSha256))
		return errorResponse(ProfileMismatch, operation,
			"profile_mismatch", "profile");

	QScopedPointer<Chess::Board> board(
		Chess::BoardFactory::create(CrazyhouseProfile::variant()));
	if (board.isNull())
		return errorResponse(InternalError, operation,
			"internal_error", "board_factory");
	if (!board->setFenString(request.fen))
		return errorResponse(InvalidFen, operation,
			"invalid_fen", "fen");

	QJsonObject profile;
	profile.insert("id", CrazyhouseProfile::id());
	profile.insert("sha256", CrazyhouseProfile::sha256());
	QJsonObject result;
	result.insert("variant", board->variant());
	result.insert("input_fen", request.fen);
	result.insert("canonical_fen", board->fenString());
	QJsonObject response;
	response.insert("schema", Schema);
	response.insert("status", "ok");
	response.insert("operation", Operation);
	response.insert("identity", identityObject());
	response.insert("profile", profile);
	response.insert("result", result);
	return writeResponse(response) ? Success : InternalError;
}
