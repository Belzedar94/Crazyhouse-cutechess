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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopedPointer>
#include <QTemporaryDir>

#include <board/board.h>
#include <board/boardfactory.h>
#include <chessplayer.h>


namespace {

const char* const FixtureSchema = "crazyhouse-referee-pregame-failure-cases/v1";
const char* const CrazyhouseStartFen =
	"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR[] w KQkq - 0 1";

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

QJsonObject findCase(const QJsonObject& fixture, const QString& id)
{
	for (const QJsonValue& value: fixture.value("cases").toArray())
	{
		const QJsonObject testCase = value.toObject();
		if (testCase.value("id").toString() == id)
			return testCase;
	}
	return QJsonObject();
}

Chess::Result::Type resultType(const QString& name)
{
	if (name == "disconnection")
		return Chess::Result::Disconnection;
	if (name == "timeout")
		return Chess::Result::Timeout;
	return Chess::Result::ResultError;
}

QString winnerName(Chess::Side side)
{
	if (side.isNull())
		return "none";
	if (side == Chess::Side::White)
		return "white";
	return "black";
}

QString stateName(ChessPlayer::State state)
{
	switch (state)
	{
	case ChessPlayer::NotStarted:
		return "not_started";
	case ChessPlayer::Observing:
		return "observing";
	case ChessPlayer::Disconnected:
		return "disconnected";
	default:
		return "other";
	}
}

class ProbePlayer: public ChessPlayer
{
	public:
		void prepareIdle()
		{
			setState(Idle);
		}

		void triggerCrash()
		{
			onCrashed();
		}

		void triggerTimeout()
		{
			onTimeout();
		}

		void makeMove(const Chess::Move&) override
		{
		}

		bool supportsVariant(const QString& variant) const override
		{
			return variant == QLatin1String("crazyhouse");
		}

		bool isHuman() const override
		{
			return false;
		}

	protected:
		void startGame() override
		{
		}

		void startThinking() override
		{
		}
};

int runChildCase(const QString& fixturePath, const QString& caseId)
{
	QString error;
	const QJsonObject fixture = loadFixture(fixturePath, &error);
	if (fixture.isEmpty() || fixture.value("schema").toString() != FixtureSchema)
		return 20;
	const QJsonObject testCase = findCase(fixture, caseId);
	if (testCase.isEmpty())
		return 21;

	ProbePlayer player;
	ProbePlayer opponent;
	QScopedPointer<Chess::Board> board;
	if (testCase.value("setup").toString() == "in_game_white")
	{
		board.reset(Chess::BoardFactory::create("crazyhouse"));
		if (board.isNull() || !board->setFenString(CrazyhouseStartFen))
			return 22;
		player.prepareIdle();
		opponent.prepareIdle();
		player.newGame(Chess::Side::White, &opponent, board.data());
	}

	int claimCount = 0;
	Chess::Result claim;
	QObject::connect(&player, &ChessPlayer::resultClaim,
		[&claimCount, &claim](const Chess::Result& result)
		{
			++claimCount;
			claim = result;
		});

	const QString trigger = testCase.value("trigger").toString();
	if (trigger == "crash")
		player.triggerCrash();
	else if (trigger == "timeout")
		player.triggerTimeout();
	else
		return 23;

	const QJsonObject expected = testCase.value("expected").toObject();
	if (claimCount != 1)
		return 24;
	if (claim.type() != resultType(expected.value("result_type").toString()))
		return 25;
	if (winnerName(claim.winner()) != expected.value("winner").toString())
		return 26;
	if (stateName(player.state()) != expected.value("player_state").toString())
		return 27;
	return 0;
}

} // anonymous namespace


class tst_CrazyhousePregameFailure: public QObject
{
	Q_OBJECT

	public:
		explicit tst_CrazyhousePregameFailure(const QString& fixturePath)
			: m_fixturePath(fixturePath)
		{
		}

	private slots:
		void initTestCase();
		void childContract_data() const;
		void childContract();

	private:
		QString m_fixturePath;
		QJsonObject m_fixture;
};


void tst_CrazyhousePregameFailure::initTestCase()
{
	QString error;
	m_fixture = loadFixture(m_fixturePath, &error);
	QVERIFY2(!m_fixture.isEmpty(), qPrintable(error));
	QCOMPARE(m_fixture.value("schema").toString(), QString::fromLatin1(FixtureSchema));
	QCOMPARE(m_fixture.value("cases").toArray().size(), 4);
}

void tst_CrazyhousePregameFailure::childContract_data() const
{
	QTest::addColumn<QString>("caseId");
	for (const QJsonValue& value: m_fixture.value("cases").toArray())
	{
		const QString id = value.toObject().value("id").toString();
		QTest::newRow(id.toUtf8().constData()) << id;
	}
}

void tst_CrazyhousePregameFailure::childContract()
{
	QFETCH(QString, caseId);
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("APPDATA", QDir(directory.path()).filePath("appdata"));
	environment.insert("LOCALAPPDATA", QDir(directory.path()).filePath("localappdata"));
	environment.insert("XDG_CONFIG_HOME", QDir(directory.path()).filePath("xdg-config"));
	environment.insert("XDG_DATA_HOME", QDir(directory.path()).filePath("xdg-data"));

	QProcess process;
	process.setProgram(QCoreApplication::applicationFilePath());
	process.setArguments({"--child-case", caseId, "--fixture", m_fixturePath});
	process.setWorkingDirectory(directory.path());
	process.setProcessEnvironment(environment);
	process.setProcessChannelMode(QProcess::SeparateChannels);
	process.start(QIODevice::ReadOnly);
	QVERIFY2(process.waitForStarted(30000), qPrintable(process.errorString()));
	if (!process.waitForFinished(120000))
	{
		process.kill();
		process.waitForFinished(30000);
		QFAIL("child process timed out");
	}
	const QByteArray errorOutput = process.readAllStandardError();
	QCOMPARE(process.exitStatus(), QProcess::NormalExit);
	QCOMPARE(process.exitCode(), 0);
	QVERIFY2(errorOutput.isEmpty(), errorOutput.constData());
}


int main(int argc, char* argv[])
{
	QCoreApplication application(argc, argv);
	const QStringList input = QCoreApplication::arguments();
	QString fixturePath;
	QString childCase;
	QStringList qtestArguments;
	qtestArguments.append(input.value(0));

	for (int i = 1; i < input.size(); ++i)
	{
		const QString argument = input.at(i);
		if (argument == "--fixture" || argument == "--child-case")
		{
			if (++i >= input.size())
				return 2;
			if (argument == "--fixture")
				fixturePath = input.at(i);
			else
				childCase = input.at(i);
		}
		else
			qtestArguments.append(argument);
	}
	if (fixturePath.isEmpty())
		return 2;
	if (!childCase.isEmpty())
		return runChildCase(fixturePath, childCase);

	QVector<QByteArray> argumentStorage;
	QVector<char*> argumentPointers;
	for (const QString& argument: qAsConst(qtestArguments))
		argumentStorage.append(argument.toLocal8Bit());
	for (QByteArray& argument: argumentStorage)
		argumentPointers.append(argument.data());

	tst_CrazyhousePregameFailure test(fixturePath);
	return QTest::qExec(&test, argumentPointers.size(), argumentPointers.data());
}

#include "tst_crazyhousepregamefailure.moc"
