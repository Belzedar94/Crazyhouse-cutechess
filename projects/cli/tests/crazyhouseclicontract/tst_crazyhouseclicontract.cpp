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

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTextCodec>


namespace {

QByteArray fileSha256(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return QByteArray();

	QCryptographicHash hash(QCryptographicHash::Sha256);
	while (!file.atEnd())
		hash.addData(file.read(1024 * 1024));
	return hash.result().toHex();
}

bool exactKeys(const QJsonObject& object,
	       const QSet<QString>& expected,
	       QString* error)
{
	const QStringList objectKeys = object.keys();
	const QSet<QString> actual(objectKeys.cbegin(), objectKeys.cend());
	if (actual == expected)
		return true;

	*error = QString("member mismatch: actual=%1 expected=%2")
		.arg(QStringList(actual.values()).join(','))
		.arg(QStringList(expected.values()).join(','));
	return false;
}

class JsonShapeScanner
{
	public:
		explicit JsonShapeScanner(const QByteArray& bytes)
			: m_bytes(bytes), m_pos(0)
		{
		}

		bool parse(QString* error)
		{
			skipSpace();
			if (!parseValue(error))
				return false;
			skipSpace();
			if (m_pos != m_bytes.size())
			{
				*error = "trailing JSON bytes";
				return false;
			}
			return true;
		}

	private:
		void skipSpace()
		{
			while (m_pos < m_bytes.size()
			&&     QByteArray(" \t\n\r").contains(m_bytes.at(m_pos)))
				++m_pos;
		}

		bool parseValue(QString* error)
		{
			skipSpace();
			if (m_pos >= m_bytes.size())
			{
				*error = "missing JSON value";
				return false;
			}

			const char token = m_bytes.at(m_pos);
			if (token == '{')
				return parseObject(error);
			if (token == '[')
				return parseArray(error);
			if (token == '"')
			{
				QString ignored;
				return parseString(&ignored, error);
			}

			const int start = m_pos;
			while (m_pos < m_bytes.size()
			&&     !QByteArray(" \t\n\r,]}").contains(m_bytes.at(m_pos)))
				++m_pos;
			if (m_pos == start)
			{
				*error = "invalid JSON token";
				return false;
			}
			return true;
		}

		bool parseObject(QString* error)
		{
			Q_ASSERT(m_bytes.at(m_pos) == '{');
			++m_pos;
			skipSpace();
			if (m_pos < m_bytes.size() && m_bytes.at(m_pos) == '}')
			{
				++m_pos;
				return true;
			}

			QSet<QString> keys;
			for (;;)
			{
				QString key;
				if (!parseString(&key, error))
					return false;
				if (keys.contains(key))
				{
					*error = QString("duplicate JSON key: %1").arg(key);
					return false;
				}
				keys.insert(key);

				skipSpace();
				if (m_pos >= m_bytes.size() || m_bytes.at(m_pos) != ':')
				{
					*error = "missing JSON colon";
					return false;
				}
				++m_pos;
				if (!parseValue(error))
					return false;

				skipSpace();
				if (m_pos >= m_bytes.size())
				{
					*error = "unterminated JSON object";
					return false;
				}
				if (m_bytes.at(m_pos) == '}')
				{
					++m_pos;
					return true;
				}
				if (m_bytes.at(m_pos) != ',')
				{
					*error = "missing JSON object comma";
					return false;
				}
				++m_pos;
				skipSpace();
			}
		}

		bool parseArray(QString* error)
		{
			Q_ASSERT(m_bytes.at(m_pos) == '[');
			++m_pos;
			skipSpace();
			if (m_pos < m_bytes.size() && m_bytes.at(m_pos) == ']')
			{
				++m_pos;
				return true;
			}

			for (;;)
			{
				if (!parseValue(error))
					return false;
				skipSpace();
				if (m_pos >= m_bytes.size())
				{
					*error = "unterminated JSON array";
					return false;
				}
				if (m_bytes.at(m_pos) == ']')
				{
					++m_pos;
					return true;
				}
				if (m_bytes.at(m_pos) != ',')
				{
					*error = "missing JSON array comma";
					return false;
				}
				++m_pos;
			}
		}

		bool parseString(QString* decoded, QString* error)
		{
			skipSpace();
			if (m_pos >= m_bytes.size() || m_bytes.at(m_pos) != '"')
			{
				*error = "expected JSON string";
				return false;
			}

			const int start = m_pos++;
			bool escaped = false;
			while (m_pos < m_bytes.size())
			{
				const unsigned char value = static_cast<unsigned char>(m_bytes.at(m_pos++));
				if (!escaped && value == '"')
				{
					const QByteArray token = m_bytes.mid(start, m_pos - start);
					QJsonParseError parseError;
					const QJsonDocument document = QJsonDocument::fromJson(
						QByteArray("[") + token + "]", &parseError);
					if (parseError.error != QJsonParseError::NoError
					||  !document.isArray()
					||  document.array().size() != 1
					||  !document.array().at(0).isString())
					{
						*error = "invalid JSON string";
						return false;
					}
					*decoded = document.array().at(0).toString();
					return true;
				}
				if (!escaped && value < 0x20)
				{
					*error = "control character in JSON string";
					return false;
				}
				if (!escaped && value == '\\')
					escaped = true;
				else
					escaped = false;
			}

			*error = "unterminated JSON string";
			return false;
		}

		QByteArray m_bytes;
		int m_pos;
};

} // anonymous namespace


class tst_CrazyhouseCliContract: public QObject
{
	Q_OBJECT

	public:
		tst_CrazyhouseCliContract(const QString& cliPath,
					 const QString& fixturePath,
					 const QString& expectedConfig)
			: m_cliPath(cliPath),
			  m_fixturePath(fixturePath),
			  m_expectedConfig(expectedConfig)
		{
		}

	private slots:
		void initTestCase();
		void processContract_data() const;
		void processContract();

	private:
		bool validateIdentity(const QJsonObject& identity, QString* error) const;
		bool validateConformanceJson(const QByteArray& output,
					     const QJsonObject& testCase,
					     QString* error) const;

		QString m_cliPath;
		QString m_fixturePath;
		QString m_expectedConfig;
		QByteArray m_cliSha256;
		QJsonObject m_fixture;
};


void tst_CrazyhouseCliContract::initTestCase()
{
	const QFileInfo cliInfo(m_cliPath);
	QVERIFY2(cliInfo.exists() && cliInfo.isFile(), qPrintable(m_cliPath));
	m_cliPath = cliInfo.canonicalFilePath();
	QVERIFY2(!m_cliPath.isEmpty(), "CLI canonical path is empty");
	m_cliSha256 = fileSha256(m_cliPath);
	QCOMPARE(m_cliSha256.size(), 64);
	QVERIFY2(!m_expectedConfig.isEmpty(), "expected build configuration is empty");

	QFile fixtureFile(m_fixturePath);
	QVERIFY2(fixtureFile.open(QIODevice::ReadOnly), qPrintable(fixtureFile.errorString()));
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(fixtureFile.readAll(), &parseError);
	QVERIFY2(parseError.error == QJsonParseError::NoError,
		 qPrintable(parseError.errorString()));
	QVERIFY(document.isObject());
	m_fixture = document.object();
	QCOMPARE(m_fixture.value("schema").toString(),
		 QString("crazyhouse-referee-cli-cases/v1"));
	QCOMPARE(m_fixture.value("cases").toArray().size(), 6);

	qInfo().noquote() << "tested_cli_path=" + m_cliPath;
	qInfo().noquote() << "tested_cli_sha256=" + QString::fromLatin1(m_cliSha256);
}

void tst_CrazyhouseCliContract::processContract_data() const
{
	QTest::addColumn<int>("caseIndex");
	const QJsonArray cases = m_fixture.value("cases").toArray();
	for (int i = 0; i < cases.size(); ++i)
	{
		const QByteArray id = cases.at(i).toObject().value("id").toString().toUtf8();
		QTest::newRow(id.constData()) << i;
	}
}

void tst_CrazyhouseCliContract::processContract()
{
	QFETCH(int, caseIndex);
	const QJsonObject testCase = m_fixture.value("cases").toArray().at(caseIndex).toObject();
	const QJsonObject expected = testCase.value("expected").toObject();
	QStringList arguments;
	for (const QJsonValue& value: testCase.value("arguments").toArray())
		arguments.append(value.toString());

	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("APPDATA", QDir(directory.path()).filePath("appdata"));
	environment.insert("LOCALAPPDATA", QDir(directory.path()).filePath("localappdata"));
	environment.insert("XDG_CONFIG_HOME", QDir(directory.path()).filePath("xdg-config"));
	environment.insert("XDG_DATA_HOME", QDir(directory.path()).filePath("xdg-data"));

	const QByteArray beforeSha256 = fileSha256(m_cliPath);
	QCOMPARE(beforeSha256, m_cliSha256);

	QProcess process;
	process.setProgram(m_cliPath);
	process.setArguments(arguments);
	process.setWorkingDirectory(directory.path());
	process.setProcessEnvironment(environment);
	process.setProcessChannelMode(QProcess::SeparateChannels);
	process.start(QIODevice::ReadWrite);
	QVERIFY2(process.waitForStarted(3000), qPrintable(process.errorString()));
	process.closeWriteChannel();
	if (!process.waitForFinished(5000))
	{
		process.kill();
		process.waitForFinished(3000);
		QFAIL("CLI process timed out");
	}

	const QByteArray output = process.readAllStandardOutput();
	const QByteArray errorOutput = process.readAllStandardError();
	QCOMPARE(process.exitStatus(), QProcess::NormalExit);
	QCOMPARE(process.exitCode(), expected.value("exit_code").toInt());
	QVERIFY2(errorOutput.isEmpty(), errorOutput.constData());

	if (testCase.value("kind").toString() == "ordinary_version_control")
	{
		QVERIFY(output.startsWith(expected.value("stdout_prefix").toString().toUtf8()));
		QVERIFY(!output.contains(expected.value("stdout_forbidden").toString().toUtf8()));
	}
	else
	{
		QString validationError;
		QVERIFY2(validateConformanceJson(output, testCase, &validationError),
			 qPrintable(validationError));
	}

	const QByteArray afterSha256 = fileSha256(m_cliPath);
	QCOMPARE(afterSha256, beforeSha256);
}

bool tst_CrazyhouseCliContract::validateIdentity(const QJsonObject& identity,
						  QString* error) const
{
	const QSet<QString> keys = {
		"clean_root_commit", "clean_root_tree", "candidate_commit", "candidate_tree",
		"cutechess_version", "build_configuration", "compiler_id", "compiler_version",
		"qt_compile_version", "qt_runtime_version", "target_system", "target_arch"
	};
	if (!exactKeys(identity, keys, error))
		return false;

	const QJsonObject source = m_fixture.value("clean_source").toObject();
	if (identity.value("clean_root_commit").toString() != source.value("commit").toString()
	||  identity.value("clean_root_tree").toString() != source.value("tree").toString())
	{
		*error = "clean source identity mismatch";
		return false;
	}

	const QRegularExpression gitObject("^[0-9a-f]{40}$");
	if (!gitObject.match(identity.value("candidate_commit").toString()).hasMatch()
	||  !gitObject.match(identity.value("candidate_tree").toString()).hasMatch())
	{
		*error = "candidate identity is not lowercase SHA-1";
		return false;
	}
	if (identity.value("build_configuration").toString() != m_expectedConfig)
	{
		*error = "build configuration mismatch";
		return false;
	}

	for (const QString& key: keys)
	{
		if (!identity.value(key).isString() || identity.value(key).toString().isEmpty())
		{
			*error = QString("empty or non-string identity field: %1").arg(key);
			return false;
		}
	}
	return true;
}

bool tst_CrazyhouseCliContract::validateConformanceJson(
	const QByteArray& output,
	const QJsonObject& testCase,
	QString* error) const
{
	if (output.startsWith("\xef\xbb\xbf"))
	{
		*error = "stdout contains a UTF-8 BOM";
		return false;
	}
	if (output.contains('\r') || output.isEmpty() || !output.endsWith('\n'))
	{
		*error = "stdout framing mismatch";
		return false;
	}

	QByteArray jsonBytes = output;
	jsonBytes.chop(1);
	if (jsonBytes.isEmpty() || jsonBytes.endsWith(' ') || jsonBytes.endsWith('\t')
	||  jsonBytes.endsWith('\n'))
	{
		*error = "stdout has non-object bytes before terminal LF";
		return false;
	}

	QTextCodec::ConverterState utf8State;
	QTextCodec::codecForName("UTF-8")->toUnicode(jsonBytes.constData(),
		jsonBytes.size(), &utf8State);
	if (utf8State.invalidChars != 0)
	{
		*error = "stdout is not valid UTF-8";
		return false;
	}

	JsonShapeScanner scanner(jsonBytes);
	if (!scanner.parse(error))
		return false;

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(jsonBytes, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		*error = QString("invalid JSON: %1").arg(parseError.errorString());
		return false;
	}

	const QJsonObject root = document.object();
	const QJsonObject expected = testCase.value("expected").toObject();
	const bool success = expected.value("status").toString() == "ok";
	const QSet<QString> rootKeys = success
		? QSet<QString>({"schema", "status", "operation", "identity", "profile", "result"})
		: QSet<QString>({"schema", "status", "operation", "identity", "error"});
	if (!exactKeys(root, rootKeys, error))
		return false;
	if (root.value("schema").toString() != "crazyhouse-referee-conformance/v1"
	||  root.value("status").toString() != expected.value("status").toString()
	||  root.value("operation").toString() != expected.value("operation").toString())
	{
		*error = "root contract value mismatch";
		return false;
	}
	if (!root.value("identity").isObject()
	||  !validateIdentity(root.value("identity").toObject(), error))
		return false;

	if (success)
	{
		const QJsonObject profile = root.value("profile").toObject();
		if (!exactKeys(profile, {"id", "sha256"}, error)
		||  profile != m_fixture.value("profile").toObject())
		{
			if (error->isEmpty())
				*error = "active profile mismatch";
			return false;
		}
		const QJsonObject result = root.value("result").toObject();
		if (!exactKeys(result, {"variant", "input_fen", "canonical_fen"}, error)
		||  result != expected.value("result").toObject())
		{
			if (error->isEmpty())
				*error = "canonical result mismatch";
			return false;
		}
	}
	else
	{
		const QJsonObject actualError = root.value("error").toObject();
		if (!exactKeys(actualError, {"code", "field"}, error)
		||  actualError != expected.value("error").toObject())
		{
			if (error->isEmpty())
				*error = "error contract mismatch";
			return false;
		}
	}
	return true;
}


int main(int argc, char* argv[])
{
	QCoreApplication application(argc, argv);
	const QStringList input = QCoreApplication::arguments();
	QString cliPath;
	QString fixturePath;
	QString expectedConfig;
	QStringList qtestArguments;
	qtestArguments.append(input.value(0));

	for (int i = 1; i < input.size(); ++i)
	{
		const QString argument = input.at(i);
		if (argument == "--cli" || argument == "--fixture" || argument == "--expected-config")
		{
			if (++i >= input.size())
				return 2;
			if (argument == "--cli")
				cliPath = input.at(i);
			else if (argument == "--fixture")
				fixturePath = input.at(i);
			else
				expectedConfig = input.at(i);
		}
		else
			qtestArguments.append(argument);
	}

	if (cliPath.isEmpty() || fixturePath.isEmpty() || expectedConfig.isEmpty())
		return 2;

	QVector<QByteArray> argumentStorage;
	QVector<char*> argumentPointers;
	for (const QString& argument: qAsConst(qtestArguments))
		argumentStorage.append(argument.toLocal8Bit());
	for (QByteArray& argument: argumentStorage)
		argumentPointers.append(argument.data());

	tst_CrazyhouseCliContract test(cliPath, fixturePath, expectedConfig);
	return QTest::qExec(&test, argumentPointers.size(), argumentPointers.data());
}

#include "tst_crazyhouseclicontract.moc"
