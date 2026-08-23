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

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QTextStream>
#include <QVector>

#include <algorithm>


namespace {

const char* const FixtureSchema = "crazyhouse-referee-bestmove-contract/v3";
const char* const ProfileId = "LICHESS_CRAZYHOUSE_2026_08_12";
const char* const ProfileHash = "d0602bc32877639f2d9a70741614882512083431b48b9f4e98a88e1067eb4d68";
const char* const ProfileToken = "LICHESS_CRAZYHOUSE_2026_08_12@d0602bc32877639f2d9a70741614882512083431b48b9f4e98a88e1067eb4d68";
const char* const ChallengePrefix = "setoption name CrazyhouseCapabilityNonce value ";
const char* const AckPrefix = "info string crazyhouse_capability_ack ";


QJsonObject loadFixture(const QString& path, QString* error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		*error = file.errorString();
		return QJsonObject();
	}
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		*error = parseError.errorString();
		return QJsonObject();
	}
	return document.object();
}


bool writeBytes(const QString& path, const QByteArray& bytes)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
		return false;
	return file.write(bytes) == bytes.size();
}


class ActorLogger
{
	public:
		explicit ActorLogger(const QString& path)
			: m_file(path),
			  m_sequence(0)
		{
		}

		bool open()
		{
			return m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
		}

		bool record(const QString& direction, const QString& line)
		{
			QJsonObject object;
			object.insert("direction", direction);
			object.insert("line", line);
			object.insert("sequence", m_sequence++);
			const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
			if (m_file.write(bytes) != bytes.size())
				return false;
			return m_file.flush();
		}

	private:
		QFile m_file;
		int m_sequence;
};


int runActor(const QStringList& arguments)
{
	QString name;
	QString logPath;
	QByteArray firstWire;
	QByteArray ponderhitWire;
	for (int i = 1; i < arguments.size(); ++i)
	{
		const QString argument = arguments.at(i);
		if (argument == "--actor")
			continue;
		if (argument == "--name" || argument == "--log"
		||  argument == "--wire-base64" || argument == "--ponderhit-wire-base64")
		{
			if (++i >= arguments.size())
				return 2;
			if (argument == "--name")
				name = arguments.at(i);
			else if (argument == "--log")
				logPath = arguments.at(i);
			else if (argument == "--wire-base64")
				firstWire = QByteArray::fromBase64(arguments.at(i).toLatin1());
			else
				ponderhitWire = QByteArray::fromBase64(arguments.at(i).toLatin1());
		}
		else
			return 2;
	}
	if (name.isEmpty() || logPath.isEmpty() || firstWire.isEmpty()
	||  ponderhitWire.isEmpty())
		return 2;

	ActorLogger logger(logPath);
	if (!logger.open() || !logger.record("meta", "actor-start:" + name))
		return 3;
	QTextStream input(stdin, QIODevice::ReadOnly);
	QTextStream output(stdout, QIODevice::WriteOnly);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	input.setCodec("UTF-8");
	output.setCodec("UTF-8");
#endif

	auto emitLine = [&](const QString& line) -> bool
	{
		if (!logger.record("out", line))
			return false;
		output << line << '\n';
		output.flush();
		return output.status() == QTextStream::Ok;
	};
	auto emitWire = [&](const QByteArray& bytes) -> bool
	{
		if (!logger.record("wire-base64", QString::fromLatin1(bytes.toBase64())))
			return false;
		output << QString::fromLatin1(bytes);
		output.flush();
		return output.status() == QTextStream::Ok;
	};

	bool firstWireSent = false;
	while (!input.atEnd())
	{
		QString line = input.readLine();
		if (line.endsWith('\r'))
			line.chop(1);
		if (!logger.record("in", line))
			return 3;
		if (line == "uci")
		{
			if (!emitLine("id name " + name)
			||  !emitLine("id author Crazyhouse-Stockfish")
			||  !emitLine("option name UCI_Variant type combo default crazyhouse var chess var crazyhouse")
			||  !emitLine(QString("option name CrazyhouseProfile type string default %1").arg(ProfileToken))
			||  !emitLine("option name CrazyhouseCapabilityNonce type string default <empty>")
			||  !emitLine("option name Ponder type check default false")
			||  !emitLine("uciok"))
				return 3;
		}
		else if (line.startsWith(ChallengePrefix))
		{
			const QString nonce = line.mid(QString::fromLatin1(ChallengePrefix).size());
			if (!logger.record("meta", "challenge:" + nonce)
			||  !emitLine(QString("%1status=ok profile=%2 profile_sha256=%3 nonce=%4")
				.arg(AckPrefix, ProfileId, ProfileHash, nonce)))
				return 3;
		}
		else if (line == "isready")
		{
			if (!emitLine("readyok"))
				return 3;
		}
		else if (line.startsWith("go ponder"))
		{
			if (!logger.record("meta", "ponder-started"))
				return 3;
		}
		else if (line.startsWith("go ") && !firstWireSent)
		{
			firstWireSent = true;
			if (!emitWire(firstWire))
				return 3;
		}
		else if (line == "ponderhit")
		{
			if (!emitWire(ponderhitWire))
				return 3;
		}
		else if (line == "quit")
		{
			logger.record("meta", "quit");
			break;
		}
	}
	logger.record("meta", "eof");
	return 0;
}


struct ActorObservation
{
	bool valid = false;
	bool sequenceExact = false;
	QStringList inputs;
	QStringList outputs;
	QStringList metadata;
};


ActorObservation readActorObservation(const QString& path)
{
	ActorObservation observation;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return observation;
	int expectedSequence = 0;
	bool sequenceExact = true;
	while (!file.atEnd())
	{
		const QByteArray line = file.readLine().trimmed();
		if (line.isEmpty())
			continue;
		QJsonParseError error;
		const QJsonDocument document = QJsonDocument::fromJson(line, &error);
		if (error.error != QJsonParseError::NoError || !document.isObject())
			return ActorObservation();
		const QJsonObject event = document.object();
		if (event.value("sequence").toInt(-1) != expectedSequence++)
			sequenceExact = false;
		const QString direction = event.value("direction").toString();
		const QString text = event.value("line").toString();
		if (direction == "in")
			observation.inputs.append(text);
		else if (direction == "out")
			observation.outputs.append(text);
		else if (direction == "meta")
			observation.metadata.append(text);
	}
	observation.valid = expectedSequence > 0;
	observation.sequenceExact = sequenceExact;
	return observation;
}


struct MatchObservation
{
	bool started = false;
	bool timedOut = false;
	QProcess::ExitStatus exitStatus = QProcess::CrashExit;
	int exitCode = -999;
	QByteArray standardOutput;
	QByteArray standardError;
	bool pgnExists = false;
	QByteArray pgn;
	ActorObservation white;
	ActorObservation black;
};


MatchObservation runMatch(const QString& cliPath,
				  const QString& root,
				  const QString& fen,
				  const QByteArray& whiteWire,
				  const QByteArray& blackWire,
				  const QByteArray& ponderhitWire,
				  int observationTimeoutMs)
{
	MatchObservation observation;
	if (!QDir().mkpath(root))
		return observation;
	for (const QString& child: {"temp", "appdata", "localappdata", "xdg-config", "xdg-data"})
		QDir().mkpath(QDir(root).filePath(child));
	const QString actorPath = QCoreApplication::applicationFilePath();
	const QString whiteLog = QDir(root).filePath("actor-white.jsonl");
	const QString blackLog = QDir(root).filePath("actor-black.jsonl");
	const QString openingPath = QDir(root).filePath("opening.epd");
	const QString pgnPath = QDir(root).filePath("match.pgn");
	if (!writeBytes(openingPath, fen.section(' ', 0, 3).toUtf8() + '\n'))
		return observation;
	const QStringList arguments = {
		"-engine", "name=bestmove-white", "cmd=" + actorPath,
		"arg=--actor", "arg=--name", "arg=bestmove-white", "arg=--log", "arg=" + whiteLog,
		"arg=--wire-base64", "arg=" + QString::fromLatin1(whiteWire.toBase64()),
		"arg=--ponderhit-wire-base64", "arg=" + QString::fromLatin1(ponderhitWire.toBase64()),
		"proto=uci",
		"-engine", "name=bestmove-black", "cmd=" + actorPath,
		"arg=--actor", "arg=--name", "arg=bestmove-black", "arg=--log", "arg=" + blackLog,
		"arg=--wire-base64", "arg=" + QString::fromLatin1(blackWire.toBase64()),
		"arg=--ponderhit-wire-base64", "arg=" + QString::fromLatin1(ponderhitWire.toBase64()),
		"proto=uci",
		"-each", "tc=1+0", "timemargin=0", "ponder",
		"-openings", "file=" + openingPath, "format=epd", "order=sequential",
		"-variant", "crazyhouse",
		"-concurrency", "1",
		"-games", "1",
		"-rounds", "1",
		"-repeat", "1",
		"-noswap",
		"-pgnout", pgnPath,
		"-debug"
	};
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("TEMP", QDir(root).filePath("temp"));
	environment.insert("TMP", QDir(root).filePath("temp"));
	environment.insert("APPDATA", QDir(root).filePath("appdata"));
	environment.insert("LOCALAPPDATA", QDir(root).filePath("localappdata"));
	environment.insert("XDG_CONFIG_HOME", QDir(root).filePath("xdg-config"));
	environment.insert("XDG_DATA_HOME", QDir(root).filePath("xdg-data"));

	QProcess process;
	process.setProgram(cliPath);
	process.setArguments(arguments);
	process.setWorkingDirectory(root);
	process.setProcessEnvironment(environment);
	process.setProcessChannelMode(QProcess::SeparateChannels);
	process.start(QIODevice::ReadOnly);
	observation.started = process.waitForStarted(30000);
	if (observation.started)
	{
		if (!process.waitForFinished(observationTimeoutMs))
		{
			observation.timedOut = true;
			process.kill();
			process.waitForFinished(30000);
		}
		observation.exitStatus = process.exitStatus();
		observation.exitCode = process.exitCode();
	}
	observation.standardOutput = process.readAllStandardOutput();
	observation.standardError = process.readAllStandardError();
	writeBytes(QDir(root).filePath("cli.stdout.bin"), observation.standardOutput);
	writeBytes(QDir(root).filePath("cli.stderr.bin"), observation.standardError);
	QFile pgnFile(pgnPath);
	observation.pgnExists = pgnFile.exists();
	if (pgnFile.open(QIODevice::ReadOnly))
		observation.pgn = pgnFile.readAll();
	observation.white = readActorObservation(whiteLog);
	observation.black = readActorObservation(blackLog);
	return observation;
}

} // namespace


class tst_CrazyhouseBestmoveContract : public QObject
{
	Q_OBJECT

	public:
		tst_CrazyhouseBestmoveContract(const QString& cliPath,
							 const QString& fixturePath,
							 const QString& artifactRoot)
			: m_cliPath(cliPath),
			  m_fixturePath(fixturePath),
			  m_artifactRoot(artifactRoot)
		{
		}

	private slots:
		void initTestCase();
		void bestmoveContract_data() const;
		void bestmoveContract();

	private:
		QString m_cliPath;
		QString m_fixturePath;
		QString m_artifactRoot;
		QScopedPointer<QTemporaryDir> m_temporaryRoot;
		QJsonObject m_fixture;
};


void tst_CrazyhouseBestmoveContract::initTestCase()
{
	QVERIFY2(QFileInfo::exists(m_cliPath), qPrintable(m_cliPath));
	QString error;
	m_fixture = loadFixture(m_fixturePath, &error);
	QVERIFY2(!m_fixture.isEmpty(), qPrintable(error));
	QCOMPARE(m_fixture.value("schema").toString(), QString::fromLatin1(FixtureSchema));
	QCOMPARE(m_fixture.value("observation_timeout_ms").toInt(), 25000);
	QCOMPARE(m_fixture.value("cases").toArray().size(), 12);
	if (m_artifactRoot.isEmpty())
	{
		m_temporaryRoot.reset(new QTemporaryDir);
		QVERIFY(m_temporaryRoot->isValid());
		m_artifactRoot = m_temporaryRoot->path();
	}
	else
	{
		QVERIFY2(!QFileInfo::exists(m_artifactRoot), "artifact root must be fresh");
		QVERIFY(QDir().mkpath(m_artifactRoot));
	}
}


void tst_CrazyhouseBestmoveContract::bestmoveContract_data() const
{
	QTest::addColumn<QString>("caseId");
	QTest::addColumn<QString>("fen");
	QTest::addColumn<QByteArray>("whiteWire");
	QTest::addColumn<QByteArray>("blackWire");
	QTest::addColumn<QByteArray>("ponderhitWire");
	QTest::addColumn<QString>("expectedClass");
	QTest::addColumn<QString>("canonicalMove");
	QTest::addColumn<bool>("expectedPonderhit");
	QTest::addColumn<QString>("expectedError");
	QTest::addColumn<QString>("expectedTermination");
	QTest::addColumn<QString>("expectedMove");
	for (const QJsonValue& value: m_fixture.value("cases").toArray())
	{
		const QJsonObject testCase = value.toObject();
		const QString id = testCase.value("id").toString();
		QTest::newRow(id.toUtf8().constData())
			<< id
			<< testCase.value("fen").toString()
			<< testCase.value("white_wire").toString().toLatin1()
			<< testCase.value("black_wire").toString().toLatin1()
			<< testCase.value("ponderhit_wire").toString().toLatin1()
			<< testCase.value("expected_class").toString()
			<< testCase.value("canonical_move").toString()
			<< testCase.value("expected_ponderhit").toBool()
			<< testCase.value("expected_error").toString()
			<< testCase.value("expected_termination").toString()
			<< testCase.value("expected_move").toString();
	}
}


void tst_CrazyhouseBestmoveContract::bestmoveContract()
{
	QFETCH(QString, caseId);
	QFETCH(QString, fen);
	QFETCH(QByteArray, whiteWire);
	QFETCH(QByteArray, blackWire);
	QFETCH(QByteArray, ponderhitWire);
	QFETCH(QString, expectedClass);
	QFETCH(QString, canonicalMove);
	QFETCH(bool, expectedPonderhit);
	QFETCH(QString, expectedError);
	QFETCH(QString, expectedTermination);
	QFETCH(QString, expectedMove);
	const QString root = QDir(m_artifactRoot).filePath(caseId + "/run-1");
	const int observationTimeoutMs = m_fixture.value("observation_timeout_ms").toInt();
	const MatchObservation observation = runMatch(
		m_cliPath, root, fen, whiteWire, blackWire, ponderhitWire,
		observationTimeoutMs);

	QVERIFY(observation.started);
	QVERIFY(!observation.timedOut);
	QCOMPARE(observation.exitStatus, QProcess::NormalExit);
	QCOMPARE(observation.exitCode, 0);
	QVERIFY(observation.white.valid);
	QVERIFY(observation.black.valid);
	QVERIFY(observation.white.sequenceExact);
	QVERIFY(observation.black.sequenceExact);
	QVERIFY(observation.white.inputs.contains("uci"));
	QVERIFY(observation.black.inputs.contains("uci"));
	QVERIFY(observation.white.outputs.contains("uciok"));
	QVERIFY(observation.black.outputs.contains("uciok"));
	QVERIFY(observation.pgnExists);
	const QByteArray combined = observation.standardOutput + '\n' + observation.standardError;
	QVERIFY2(combined.contains("Started game 1 of 1"), combined.constData());
	QVERIFY2(combined.contains("Finished game 1"), combined.constData());

	const auto acceptedPosition = [&](const QString& move) -> bool
	{
		return std::any_of(observation.black.inputs.cbegin(), observation.black.inputs.cend(),
			[&](const QString& line) { return line.startsWith("position ") && line.contains(" moves " + move); });
	};
	const auto blackSawAnyAcceptedMove = [&]() -> bool
	{
		return std::any_of(observation.black.inputs.cbegin(), observation.black.inputs.cend(),
			[](const QString& line) { return line.startsWith("position ") && line.contains(" moves "); });
	};

	if (expectedClass == "accepted")
	{
		QVERIFY2(acceptedPosition(canonicalMove), combined.constData());
		QVERIFY(observation.pgn.contains(canonicalMove.toUtf8()));
		QCOMPARE(observation.white.inputs.contains("ponderhit"), expectedPonderhit);
		if (expectedPonderhit)
			QVERIFY(observation.pgn.contains("Kg8"));
	}
	else if (expectedClass == "protocol_failure")
	{
		QVERIFY2(combined.contains(expectedError.toUtf8()), combined.constData());
		QVERIFY(!blackSawAnyAcceptedMove());
		QVERIFY(observation.pgn.contains(QString("[Termination \"%1\"]")
			.arg(expectedTermination).toUtf8()));
	}
	else if (expectedClass == "illegal_move")
	{
		QVERIFY2(combined.contains(QString("makes an illegal move: %1")
			.arg(expectedMove).toUtf8()), combined.constData());
		QVERIFY(!blackSawAnyAcceptedMove());
		QVERIFY(observation.pgn.contains(QString("[Termination \"%1\"]")
			.arg(expectedTermination).toUtf8()));
	}
	else if (expectedClass == "timeout")
	{
		QVERIFY2(combined.contains("loses on time"), combined.constData());
		QVERIFY(!blackSawAnyAcceptedMove());
		QVERIFY(observation.pgn.contains(QString("[Termination \"%1\"]")
			.arg(expectedTermination).toUtf8()));
	}
	else
		QFAIL("unknown expected class");
}


int main(int argc, char* argv[])
{
	QCoreApplication application(argc, argv);
	const QStringList input = QCoreApplication::arguments();
	if (input.contains("--actor"))
		return runActor(input);

	QString cliPath;
	QString fixturePath;
	QString artifactRoot;
	QStringList qtestArguments;
	qtestArguments.append(input.value(0));
	for (int i = 1; i < input.size(); ++i)
	{
		const QString argument = input.at(i);
		if (argument == "--cli" || argument == "--fixture" || argument == "--artifact-root")
		{
			if (++i >= input.size())
				return 2;
			if (argument == "--cli")
				cliPath = input.at(i);
			else if (argument == "--fixture")
				fixturePath = input.at(i);
			else
				artifactRoot = input.at(i);
		}
		else
			qtestArguments.append(argument);
	}
	if (cliPath.isEmpty() || fixturePath.isEmpty())
		return 2;

	QVector<QByteArray> argumentStorage;
	QVector<char*> argumentPointers;
	for (const QString& argument: qAsConst(qtestArguments))
		argumentStorage.append(argument.toLocal8Bit());
	for (QByteArray& argument: argumentStorage)
		argumentPointers.append(argument.data());

	tst_CrazyhouseBestmoveContract test(cliPath, fixturePath, artifactRoot);
	return QTest::qExec(&test, argumentPointers.size(), argumentPointers.data());
}

#include "tst_crazyhousebestmovecontract.moc"
