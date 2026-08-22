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
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QScopedPointer>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QVector>

#include <algorithm>


namespace {

const char* const FixtureSchema = "crazyhouse-referee-capability-ingress-cases/v1";
const char* const ControlFixtureSchema = "crazyhouse-referee-standard-uci-control/v1";
const char* const ProfileId = "LICHESS_CRAZYHOUSE_2026_08_12";
const char* const ProfileHash = "d0602bc32877639f2d9a70741614882512083431b48b9f4e98a88e1067eb4d68";
const char* const ZeroNonce = "00000000000000000000000000000000";
const char* const ChallengePrefix = "setoption name CrazyhouseCapabilityNonce value ";
const char* const AckPrefix = "info string CrazyhouseCapabilityAck ";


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


QString readPeerNonce(const QString& sharedDir, const QString& peerName)
{
	const QString path = QDir(sharedDir).filePath(peerName + ".nonce");
	QElapsedTimer timer;
	timer.start();
	while (!QFileInfo::exists(path) && timer.elapsed() < 5000)
		QThread::msleep(5);
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return QString();
	return QString::fromLatin1(file.readAll()).trimmed();
}


int runActor(const QStringList& arguments)
{
	QString mode;
	QString name;
	QString logPath;
	QString sharedDir;
	QString peerName;
	for (int i = 1; i < arguments.size(); ++i)
	{
		const QString argument = arguments.at(i);
		if (argument == "--actor")
			continue;
		if (argument == "--mode" || argument == "--name" || argument == "--log"
		||  argument == "--shared-dir" || argument == "--peer-name")
		{
			if (++i >= arguments.size())
				return 2;
			if (argument == "--mode")
				mode = arguments.at(i);
			else if (argument == "--name")
				name = arguments.at(i);
			else if (argument == "--log")
				logPath = arguments.at(i);
			else if (argument == "--shared-dir")
				sharedDir = arguments.at(i);
			else
				peerName = arguments.at(i);
		}
		else
			return 2;
	}
	if (mode.isEmpty() || name.isEmpty() || logPath.isEmpty()
	||  sharedDir.isEmpty() || peerName.isEmpty())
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
	auto emitValidDeclarations = [&]() -> bool
	{
		return emitLine(QString("option name CrazyhouseProfile type string default %1").arg(ProfileId))
		    && emitLine(QString("option name CrazyhouseProfileHash type string default %1").arg(ProfileHash))
		    && emitLine("option name CrazyhouseCapabilityNonce type string default none");
	};
	auto emitAck = [&](const QString& profile, const QString& hash, const QString& nonce) -> bool
	{
		return emitLine(QString("%1%2 %3 %4").arg(AckPrefix, profile, hash, nonce));
	};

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
			||  !emitLine("id author Crazyhouse-Stockfish"))
				return 3;
			if (mode == "standard-no-variant")
			{
				if (!emitLine("uciok"))
					return 3;
				continue;
			}
			if (!emitLine("option name UCI_Variant type combo default chess var chess var crazyhouse"))
				return 3;
			if (mode == "missing-declarations")
			{
				// Deliberately omit all capability declarations.
			}
			else if (mode == "wrong-profile-declaration")
			{
				if (!emitLine("option name CrazyhouseProfile type string default WRONG_PROFILE")
				||  !emitLine(QString("option name CrazyhouseProfileHash type string default %1").arg(ProfileHash))
				||  !emitLine("option name CrazyhouseCapabilityNonce type string default none"))
					return 3;
			}
			else if (mode == "wrong-hash-declaration")
			{
				if (!emitLine(QString("option name CrazyhouseProfile type string default %1").arg(ProfileId))
				||  !emitLine(QString("option name CrazyhouseProfileHash type string default %1").arg(QString(64, '0')))
				||  !emitLine("option name CrazyhouseCapabilityNonce type string default none"))
					return 3;
			}
			else if (mode == "duplicate-profile-declaration")
			{
				if (!emitValidDeclarations()
				||  !emitLine(QString("option name CrazyhouseProfile type string default %1").arg(ProfileId)))
					return 3;
			}
			else if (mode == "duplicate-nonce-declaration")
			{
				if (!emitValidDeclarations()
				||  !emitLine("option name CrazyhouseCapabilityNonce type string default none"))
					return 3;
			}
			else if (!emitValidDeclarations())
				return 3;
			if (!emitLine("uciok"))
				return 3;
		}
		else if (line.startsWith(ChallengePrefix))
		{
			const QString nonce = line.mid(QString::fromLatin1(ChallengePrefix).size());
			if (!logger.record("meta", "challenge:" + nonce))
				return 3;
			const QString noncePath = QDir(sharedDir).filePath(name + ".nonce");
			if (!writeBytes(noncePath, nonce.toLatin1()))
				return 3;

			if (mode == "missing-acknowledgement")
			{
				// Deliberately emit no acknowledgement.
			}
			else if (mode == "wrong-acknowledgement")
			{
				if (!emitAck("WRONG_PROFILE", ProfileHash, nonce))
					return 3;
			}
			else if (mode == "stale-acknowledgement")
			{
				if (!emitAck(ProfileId, ProfileHash, ZeroNonce))
					return 3;
			}
			else if (mode == "duplicate-acknowledgement")
			{
				if (!emitAck(ProfileId, ProfileHash, nonce)
				||  !emitAck(ProfileId, ProfileHash, nonce))
					return 3;
			}
			else if (mode == "cross-engine-acknowledgement")
			{
				const QString peerNonce = readPeerNonce(sharedDir, peerName);
				if (peerNonce.isEmpty() || !emitAck(ProfileId, ProfileHash, peerNonce))
					return 3;
			}
			else if (!emitAck(ProfileId, ProfileHash, nonce))
				return 3;
		}
		else if (line == "isready")
		{
			if (!emitLine("readyok"))
				return 3;
		}
		else if (line.startsWith("go"))
		{
			if (!emitLine("bestmove 0000"))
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
	QString challengeNonce;
	QStringList ackProfiles;
	QStringList ackHashes;
	QStringList ackNonces;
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
		{
			observation.outputs.append(text);
			if (text.startsWith(AckPrefix))
			{
				const QStringList tokens = text.split(' ', Qt::KeepEmptyParts);
				if (tokens.size() == 6)
				{
					observation.ackProfiles.append(tokens.at(3));
					observation.ackHashes.append(tokens.at(4));
					observation.ackNonces.append(tokens.at(5));
				}
			}
		}
		else if (direction == "meta" && text.startsWith("challenge:"))
			observation.challengeNonce = text.mid(10);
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
				  const QString& whiteMode,
				  const QString& blackMode,
				  const QString& variant)
{
	MatchObservation observation;
	if (!QDir().mkpath(root))
		return observation;
	for (const QString& child: {"temp", "appdata", "localappdata", "xdg-config", "xdg-data"})
		QDir().mkpath(QDir(root).filePath(child));
	const QString actorPath = QCoreApplication::applicationFilePath();
	const QString whiteLog = QDir(root).filePath("actor-white.jsonl");
	const QString blackLog = QDir(root).filePath("actor-black.jsonl");
	const QString pgnPath = QDir(root).filePath("match.pgn");
	const QStringList arguments = {
		"-engine", "name=cap-white", "cmd=" + actorPath,
		"arg=--actor", "arg=--mode", "arg=" + whiteMode,
		"arg=--name", "arg=cap-white", "arg=--log", "arg=" + whiteLog,
		"arg=--shared-dir", "arg=" + root, "arg=--peer-name", "arg=cap-black", "proto=uci",
		"-engine", "name=cap-black", "cmd=" + actorPath,
		"arg=--actor", "arg=--mode", "arg=" + blackMode,
		"arg=--name", "arg=cap-black", "arg=--log", "arg=" + blackLog,
		"arg=--shared-dir", "arg=" + root, "arg=--peer-name", "arg=cap-white", "proto=uci",
		"-each", "tc=60+0", "timemargin=1000",
		"-variant", variant,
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
		if (!process.waitForFinished(30000))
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


class tst_CrazyhouseCapabilityContract : public QObject
{
	Q_OBJECT

	public:
		tst_CrazyhouseCapabilityContract(const QString& cliPath,
								 const QString& fixturePath,
								 const QString& controlFixturePath,
								 const QString& artifactRoot)
			: m_cliPath(cliPath),
			  m_fixturePath(fixturePath),
			  m_controlFixturePath(controlFixturePath),
			  m_artifactRoot(artifactRoot)
		{
		}

	private slots:
		void initTestCase();
		void capabilityContract_data() const;
		void capabilityContract();
		void standardUciControl();

	private:
		QString m_cliPath;
		QString m_fixturePath;
		QString m_controlFixturePath;
		QString m_artifactRoot;
		QScopedPointer<QTemporaryDir> m_temporaryRoot;
		QJsonObject m_fixture;
		QJsonObject m_controlFixture;
};


void tst_CrazyhouseCapabilityContract::initTestCase()
{
	QVERIFY2(QFileInfo::exists(m_cliPath), qPrintable(m_cliPath));
	QString error;
	m_fixture = loadFixture(m_fixturePath, &error);
	QVERIFY2(!m_fixture.isEmpty(), qPrintable(error));
	QCOMPARE(m_fixture.value("schema").toString(), QString::fromLatin1(FixtureSchema));
	QCOMPARE(m_fixture.value("cases").toArray().size(), 11);
	error.clear();
	m_controlFixture = loadFixture(m_controlFixturePath, &error);
	QVERIFY2(!m_controlFixture.isEmpty(), qPrintable(error));
	QCOMPARE(m_controlFixture.value("schema").toString(),
		 QString::fromLatin1(ControlFixtureSchema));
	QVERIFY(m_controlFixture.value("case").isObject());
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


void tst_CrazyhouseCapabilityContract::capabilityContract_data() const
{
	QTest::addColumn<QString>("caseId");
	QTest::addColumn<QString>("whiteMode");
	QTest::addColumn<QString>("blackMode");
	QTest::addColumn<int>("expectedExit");
	QTest::addColumn<QString>("expectedError");
	QTest::addColumn<bool>("challengeExpected");
	QTest::addColumn<int>("ackCount");
	QTest::addColumn<bool>("positive");
	QTest::addColumn<int>("runs");
	for (const QJsonValue& value: m_fixture.value("cases").toArray())
	{
		const QJsonObject testCase = value.toObject();
		const QString id = testCase.value("id").toString();
		QTest::newRow(id.toUtf8().constData())
			<< id
			<< testCase.value("white_mode").toString()
			<< testCase.value("black_mode").toString()
			<< testCase.value("expected_exit").toInt()
			<< testCase.value("expected_error").toString()
			<< testCase.value("challenge_expected").toBool()
			<< testCase.value("ack_count_per_actor").toInt()
			<< testCase.value("positive").toBool()
			<< testCase.value("runs").toInt();
	}
}


void tst_CrazyhouseCapabilityContract::capabilityContract()
{
	QFETCH(QString, caseId);
	QFETCH(QString, whiteMode);
	QFETCH(QString, blackMode);
	QFETCH(int, expectedExit);
	QFETCH(QString, expectedError);
	QFETCH(bool, challengeExpected);
	QFETCH(int, ackCount);
	QFETCH(bool, positive);
	QFETCH(int, runs);
	QList<MatchObservation> observations;
	for (int run = 1; run <= runs; ++run)
	{
		const QString root = QDir(m_artifactRoot).filePath(
			QString("%1/run-%2").arg(caseId).arg(run));
		observations.append(runMatch(m_cliPath, root, whiteMode, blackMode, "crazyhouse"));
	}

	QSet<QString> freshNonces;
	const QRegularExpression noncePattern("^[0-9a-f]{32}$");
	for (const MatchObservation& observation: observations)
	{
		QVERIFY(observation.started);
		QVERIFY(!observation.timedOut);
		QCOMPARE(observation.exitStatus, QProcess::NormalExit);
		QCOMPARE(observation.exitCode, expectedExit);
		QVERIFY(observation.white.valid);
		QVERIFY(observation.black.valid);
		QVERIFY(observation.white.sequenceExact);
		QVERIFY(observation.black.sequenceExact);
		for (const ActorObservation* actor: {&observation.white, &observation.black})
		{
			QVERIFY(actor->inputs.contains("uci"));
			QVERIFY(actor->outputs.contains("uciok"));
			QVERIFY(actor->outputs.contains(
				"option name UCI_Variant type combo default chess var chess var crazyhouse"));
			QCOMPARE(!actor->challengeNonce.isEmpty(), challengeExpected);
			QCOMPARE(actor->ackNonces.size(), ackCount);
		}

		const QByteArray combined = observation.standardOutput + '\n' + observation.standardError;
		if (!positive)
		{
			QVERIFY2(combined.contains(expectedError.toUtf8()), combined.constData());
			QVERIFY(!combined.contains("Started game 1 of 1"));
			QVERIFY(!combined.contains("Finished game 1"));
			QVERIFY(!observation.pgnExists || observation.pgn.isEmpty());
			for (const ActorObservation* actor: {&observation.white, &observation.black})
			{
				QVERIFY(!actor->inputs.contains("ucinewgame"));
				QVERIFY(std::none_of(actor->inputs.cbegin(), actor->inputs.cend(),
					[](const QString& line) { return line.startsWith("position ") || line.startsWith("go "); }));
			}
			if (caseId == "cross-engine-acknowledgement")
			{
				QCOMPARE(observation.white.ackNonces.value(0), observation.black.challengeNonce);
				QCOMPARE(observation.black.ackNonces.value(0), observation.white.challengeNonce);
				QVERIFY(observation.white.challengeNonce != observation.black.challengeNonce);
			}
			else if (caseId == "stale-acknowledgement")
			{
				QCOMPARE(observation.white.ackNonces.value(0), QString::fromLatin1(ZeroNonce));
				QCOMPARE(observation.black.ackNonces.value(0), QString::fromLatin1(ZeroNonce));
			}
			else if (caseId == "wrong-acknowledgement")
			{
				QCOMPARE(observation.white.ackProfiles.value(0), QString("WRONG_PROFILE"));
				QCOMPARE(observation.black.ackProfiles.value(0), QString("WRONG_PROFILE"));
			}
		}
		else
		{
			QVERIFY2(observation.standardError.isEmpty(), observation.standardError.constData());
			QVERIFY(combined.contains("Started game 1 of 1"));
			QVERIFY(combined.contains("Finished game 1"));
			QVERIFY(observation.pgnExists);
			QVERIFY(observation.pgn.contains("[Variant \"crazyhouse\"]"));
			QVERIFY(observation.pgn.contains("[Result \"0-1\"]"));
			QVERIFY(observation.pgn.contains("[Termination \"illegal move\"]"));
			for (const ActorObservation* actor: {&observation.white, &observation.black})
			{
				QVERIFY(noncePattern.match(actor->challengeNonce).hasMatch());
				QCOMPARE(actor->ackProfiles.value(0), QString::fromLatin1(ProfileId));
				QCOMPARE(actor->ackHashes.value(0), QString::fromLatin1(ProfileHash));
				QCOMPARE(actor->ackNonces.value(0), actor->challengeNonce);
				QVERIFY(actor->inputs.contains("ucinewgame"));
				QVERIFY(std::any_of(actor->inputs.cbegin(), actor->inputs.cend(),
					[](const QString& line) { return line.startsWith("position "); }));
				freshNonces.insert(actor->challengeNonce);
			}
			QVERIFY(std::any_of(observation.white.inputs.cbegin(), observation.white.inputs.cend(),
				[](const QString& line) { return line.startsWith("go "); })
			     || std::any_of(observation.black.inputs.cbegin(), observation.black.inputs.cend(),
				[](const QString& line) { return line.startsWith("go "); }));
		}
	}
	if (positive)
		QCOMPARE(freshNonces.size(), runs * 2);
}


void tst_CrazyhouseCapabilityContract::standardUciControl()
{
	const QJsonObject testCase = m_controlFixture.value("case").toObject();
	const QString caseId = testCase.value("id").toString();
	const QString root = QDir(m_artifactRoot).filePath(caseId + "/run-1");
	const MatchObservation observation = runMatch(
		m_cliPath,
		root,
		testCase.value("white_mode").toString(),
		testCase.value("black_mode").toString(),
		testCase.value("variant").toString());

	QVERIFY(observation.started);
	QVERIFY(!observation.timedOut);
	QCOMPARE(observation.exitStatus, QProcess::NormalExit);
	QCOMPARE(observation.exitCode, testCase.value("expected_exit").toInt());
	QVERIFY2(observation.standardError.isEmpty(), observation.standardError.constData());
	QVERIFY(observation.white.valid);
	QVERIFY(observation.black.valid);
	QVERIFY(observation.white.sequenceExact);
	QVERIFY(observation.black.sequenceExact);

	const QJsonArray forbiddenInputs = testCase.value("forbidden_engine_inputs").toArray();
	const QJsonArray forbiddenOutputs = testCase.value("forbidden_engine_outputs").toArray();
	for (const ActorObservation* actor: {&observation.white, &observation.black})
	{
		QVERIFY(actor->inputs.contains("uci"));
		QVERIFY(actor->inputs.contains("isready"));
		QVERIFY(actor->inputs.contains("ucinewgame"));
		QVERIFY(actor->inputs.contains("position startpos"));
		QVERIFY(actor->outputs.contains("id author Crazyhouse-Stockfish"));
		QVERIFY(actor->outputs.contains("uciok"));
		QVERIFY(actor->outputs.contains("readyok"));
		QVERIFY(actor->challengeNonce.isEmpty());
		QVERIFY(actor->ackProfiles.isEmpty());
		QVERIFY(actor->ackHashes.isEmpty());
		QVERIFY(actor->ackNonces.isEmpty());
		for (const QJsonValue& value: forbiddenInputs)
		{
			const QString prefix = value.toString();
			QVERIFY(std::none_of(actor->inputs.cbegin(), actor->inputs.cend(),
				[&](const QString& line) { return line.startsWith(prefix); }));
		}
		for (const QJsonValue& value: forbiddenOutputs)
		{
			const QString prefix = value.toString();
			QVERIFY(std::none_of(actor->outputs.cbegin(), actor->outputs.cend(),
				[&](const QString& line) { return line.startsWith(prefix); }));
		}
	}
	QVERIFY(observation.white.outputs.contains("id name cap-white"));
	QVERIFY(observation.black.outputs.contains("id name cap-black"));
	QVERIFY(std::any_of(observation.white.inputs.cbegin(), observation.white.inputs.cend(),
		[](const QString& line) { return line.startsWith("go "); })
	     || std::any_of(observation.black.inputs.cbegin(), observation.black.inputs.cend(),
		[](const QString& line) { return line.startsWith("go "); }));
	QVERIFY(observation.white.outputs.contains("bestmove 0000")
	     || observation.black.outputs.contains("bestmove 0000"));

	const QByteArray combined = observation.standardOutput + '\n' + observation.standardError;
	QVERIFY(combined.contains("Started game 1 of 1"));
	QVERIFY(combined.contains("Finished game 1"));
	QVERIFY(observation.pgnExists);
	QVERIFY(!observation.pgn.contains("[Variant \""));
	QVERIFY(observation.pgn.contains(QString("[Result \"%1\"]")
		.arg(testCase.value("expected_result").toString()).toUtf8()));
	QVERIFY(observation.pgn.contains(QString("[Termination \"%1\"]")
		.arg(testCase.value("expected_termination").toString()).toUtf8()));
}


int main(int argc, char* argv[])
{
	QCoreApplication application(argc, argv);
	const QStringList input = QCoreApplication::arguments();
	if (input.contains("--actor"))
		return runActor(input);

	QString cliPath;
	QString fixturePath;
	QString controlFixturePath;
	QString artifactRoot;
	QStringList qtestArguments;
	qtestArguments.append(input.value(0));
	for (int i = 1; i < input.size(); ++i)
	{
		const QString argument = input.at(i);
		if (argument == "--cli" || argument == "--fixture"
		||  argument == "--control-fixture" || argument == "--artifact-root")
		{
			if (++i >= input.size())
				return 2;
			if (argument == "--cli")
				cliPath = input.at(i);
			else if (argument == "--fixture")
				fixturePath = input.at(i);
			else if (argument == "--control-fixture")
				controlFixturePath = input.at(i);
			else
				artifactRoot = input.at(i);
		}
		else
			qtestArguments.append(argument);
	}
	if (cliPath.isEmpty() || fixturePath.isEmpty() || controlFixturePath.isEmpty())
		return 2;

	QVector<QByteArray> argumentStorage;
	QVector<char*> argumentPointers;
	for (const QString& argument: qAsConst(qtestArguments))
		argumentStorage.append(argument.toLocal8Bit());
	for (QByteArray& argument: argumentStorage)
		argumentPointers.append(argument.data());

	tst_CrazyhouseCapabilityContract test(
		cliPath, fixturePath, controlFixturePath, artifactRoot);
	return QTest::qExec(&test, argumentPointers.size(), argumentPointers.data());
}

#include "tst_crazyhousecapabilitycontract.moc"
