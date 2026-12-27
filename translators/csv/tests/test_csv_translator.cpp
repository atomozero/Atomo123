/*
	test_csv_translator.cpp

	Test diretto del translator CSV/ASCD: parte da un CSV di esempio,
	lo traduce in formato nativo ASCD tramite Translate(), poi
	ritraduce l'ASCD in CSV e verifica che i valori sopravvivano al
	giro completo (round-trip CSV -> ASCD -> CSV).

	Copyright (c) 2026 Andrea Bernardi. Licenza MIT (vedi LICENSE alla
	radice del repository).
*/

#include <cstdio>
#include <cstring>
#include <string>

#include <DataIO.h>
#include <TranslatorFormats.h>

#include "CsvTranslator.h"

static int gFailures = 0;

static void Check(bool condition, const char *what)
{
	if (condition)
		printf("OK   %s\n", what);
	else
	{
		printf("FAIL %s\n", what);
		gFailures++;
	}
}

// Una cartella "ASC2" come la salva il programma: nome e lunghezza prima
// di ogni foglio. Il secondo foglio non e' leggibile apposta: chi esporta
// deve fermarsi al primo.
static void WriteBookForTest(BMallocIO* sheet, BMallocIO* book)
{
	int32 count = 2, nameLength = 7, length = (int32)sheet->BufferLength();
	book->Write("ASC2", 4);
	book->Write(&count, sizeof(count));
	book->Write(&nameLength, sizeof(nameLength));
	book->Write("Foglio1", nameLength);
	book->Write(&length, sizeof(length));
	book->Write(sheet->Buffer(), length);
	book->Write(&nameLength, sizeof(nameLength));
	book->Write("Foglio2", nameLength);
	length = 4;
	book->Write(&length, sizeof(length));
	book->Write("XXXX", length);
	book->Seek(0, SEEK_SET);
}

int main()
{
	setvbuf(stdout, NULL, _IONBF, 0);

	BTranslator *translator = make_nth_translator(0, 0, 0);
	Check(translator != NULL, "make_nth_translator crea il translator");

	// "P-EL-a" e' il testo ambiguo reale che ha corrotto XLSX in una
	// formula NaN (vedi commit 670425b, "P-EL-a"/"P-EL-b" da una
	// tabella strutturata reale, colonna Codice): tre nomi non
	// definiti concatenati da un "meno" sono sintatticamente
	// un'espressione valida per un parser di formule completo. CSV
	// passa invece da CTextConverter::ConvertFromText
	// (engine/src/FileSys/Text2Cells.cpp), che scandisce un solo
	// token (CParser::ScanFirstToken) e ripiega sul testo intero non
	// appena resta qualcosa dopo quel token -- diverso dal bug XLSX
	// (che passava per Parse(), un'analisi completa dell'espressione)
	// per costruzione, ma verificato qui piuttosto che assunto.
	const char *sampleCsv = "10,60\n20,\nCiao,\nP-EL-a,\n";
	BMemoryIO csvIn(sampleCsv, strlen(sampleCsv));

	translator_info csvInfo;
	status_t err = translator->Identify(&csvIn, NULL, NULL, &csvInfo, kAtomoNativeFormat);
	Check(err == B_OK, "Identify riconosce il CSV di esempio");
	Check(csvInfo.type == kAtomoCsvFormat, "Identify classifica il tipo come CSV");

	csvIn.Seek(0, SEEK_SET);
	BMallocIO ascdOut;
	err = translator->Translate(&csvIn, &csvInfo, NULL, kAtomoNativeFormat, &ascdOut);
	Check(err == B_OK, "Translate CSV -> ASCD riesce");

	// Bug reale, crash vero di Tracker catturato in un .report: il
	// thumbnail worker chiama BTranslatorRoster::Translate() con
	// info=NULL per ogni file mentre genera le anteprime (significa
	// "identifica tu stesso il formato sorgente", documentato nel
	// Translation Kit), senza mai passare da Identify() prima.
	csvIn.Seek(0, SEEK_SET);
	BMallocIO ascdOutNullInfo;
	status_t errNullInfo = translator->Translate(&csvIn, NULL, NULL, kAtomoNativeFormat, &ascdOutNullInfo);
	Check(errNullInfo == B_OK, "Translate con info=NULL (come fa Tracker per le anteprime) non crasha, si identifica da solo");

	ascdOut.Seek(0, SEEK_SET);
	translator_info ascdInfo;
	err = translator->Identify(&ascdOut, NULL, NULL, &ascdInfo, kAtomoCsvFormat);
	Check(err == B_OK, "Identify riconosce l'ASCD appena generato");
	Check(ascdInfo.type == kAtomoNativeFormat, "Identify classifica il tipo come ASCD");

	ascdOut.Seek(0, SEEK_SET);
	BMallocIO csvRoundtrip;
	err = translator->Translate(&ascdOut, &ascdInfo, NULL, kAtomoCsvFormat, &csvRoundtrip);
	Check(err == B_OK, "Translate ASCD -> CSV riesce");

	const char *result = (const char *)csvRoundtrip.Buffer();
	size_t resultLen = csvRoundtrip.BufferLength();
	printf("--- CSV round-trip ---\n%.*s\n----------------------\n",
		(int)resultLen, result);

	Check(strstr(result, "10") != NULL, "il round-trip contiene il valore 10");
	Check(strstr(result, "20") != NULL, "il round-trip contiene il valore 20");
	Check(strstr(result, "Ciao") != NULL, "il round-trip contiene il testo Ciao");
	Check(strstr(result, "P-EL-a") != NULL,
		"\"P-EL-a\" sopravvive letterale al giro CSV -> ASCD -> CSV, non sparisce");
	Check(strstr(result, "NaN") == NULL,
		"\"P-EL-a\" non e' MAI diventato una formula che calcola NaN (bug reale gia' corretto per XLSX)");

	// Identify non deve accettare contenuto binario come "forse CSV"
	// (bug reale scoperto verificando le immagini incorporate del
	// filtro XLS legacy: un JPEG veniva riconosciuto come CSV con
	// priorita' sufficiente a far fallire BTranslatorRoster::Translate
	// quando cercava un bitmap, con "No translator found" -- vedi
	// LooksLikeText in CsvTranslator.cpp).
	{
		const unsigned char jpegHeader[] = {
			0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46,
			0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
			0xFF, 0xDB, 0x00, 0x43, 0x00, 0x03, 0x02, 0x02, 0x02, 0x02,
			0x02, 0x03, 0x02, 0x02, 0x02, 0x03, 0x03, 0x03, 0x03, 0x04,
		};
		BMemoryIO jpegIn(jpegHeader, sizeof(jpegHeader));
		translator_info jpegInfo;
		status_t jpegErr = translator->Identify(&jpegIn, NULL, NULL, &jpegInfo, 0);
		Check(jpegErr != B_OK,
			"Identify rifiuta l'intestazione binaria di un JPEG, non la accetta come \"forse CSV\"");
	}
	{
		const unsigned char nulBytes[] = { 'a', ',', 'b', 0x00, ',', 'c', '\n' };
		BMemoryIO nulIn(nulBytes, sizeof(nulBytes));
		translator_info nulInfo;
		status_t nulErr = translator->Identify(&nulIn, NULL, NULL, &nulInfo, 0);
		Check(nulErr != B_OK,
			"Identify rifiuta un contenuto con un byte NUL, mai presente in un CSV genuino");
	}

	// Identify non deve rivendicare un testo qualunque quando chi chiama
	// vuole un formato che questo traduttore non produce (bug reale:
	// StyledEdit chiede B_STYLED_TEXT_FORMAT, CsvTranslator vinceva su
	// STXTTranslator e ogni file di testo falliva con "Unsupported
	// format"). Senza formato richiesto il testo resta "forse CSV".
	{
		const char plainText[] = "mkdir -p /boot/home/test\ncp a b\n";
		BMemoryIO textIn(plainText, sizeof(plainText) - 1);
		translator_info textInfo;
		status_t styledErr = translator->Identify(&textIn, NULL, NULL,
			&textInfo, B_STYLED_TEXT_FORMAT);
		Check(styledErr == B_NO_TRANSLATOR,
			"Identify non rivendica un testo quando si chiede B_STYLED_TEXT_FORMAT");
		status_t textErr = translator->Identify(&textIn, NULL, NULL,
			&textInfo, B_TRANSLATOR_TEXT);
		Check(textErr == B_NO_TRANSLATOR,
			"Identify non rivendica un testo quando si chiede B_TRANSLATOR_TEXT");
		status_t anyErr = translator->Identify(&textIn, NULL, NULL, &textInfo, 0);
		Check(anyErr == B_OK && textInfo.type == kAtomoCsvFormat,
			"Senza formato richiesto un testo resta riconosciuto come CSV");
	}

	// Il CSV scritto: fine riga "\n" (era "\r", il vecchio Mac: altri
	// programmi leggevano tutto come una riga sola), virgolette raddoppiate
	// dentro un testo, e molte righe vuote in mezzo (il buffer di
	// ConvertToText era di 400 byte e ne scriveva una per riga vuota).
	{
		std::string text = "\"dice \"\"ciao\"\"\",\"nastro 7\"\" blu\",\"x,y\"\r\n1,2,3\n";
		text.append(1000, '\n');
		text += "\"ultima\"\n";
		BMemoryIO in(text.data(), text.size());
		BMallocIO sheet;
		status_t inErr = translator->Translate(&in, NULL, NULL, kAtomoNativeFormat, &sheet);
		Check(inErr == B_OK, "CSV con virgolette e 1000 righe vuote si legge");

		sheet.Seek(0, SEEK_SET);
		BMallocIO out;
		status_t outErr = translator->Translate(&sheet, NULL, NULL, kAtomoCsvFormat, &out);
		Check(outErr == B_OK, "e si riscrive");

		std::string expected = "\"dice \"\"ciao\"\"\",\"nastro 7\"\" blu\",\"x,y\"\n1,2,3";
		expected.append(1001, '\n');
		expected += "\"ultima\"";
		std::string written((const char*)out.Buffer(), out.BufferLength());
		Check(written == expected,
			"uguale all'originale: virgolette, righe vuote e fine riga \\n");
		if (written != expected)
			printf("scritti %zu byte invece di %zu: [%.60s]\n", written.size(),
				expected.size(), written.c_str());

		BMallocIO book, bookOut;
		WriteBookForTest(&sheet, &book);
		status_t bookErr = translator->Translate(&book, NULL, NULL, kAtomoCsvFormat, &bookOut);
		Check(bookErr == B_OK && std::string((const char*)bookOut.Buffer(),
				bookOut.BufferLength()) == expected,
			"una cartella ASC2 si esporta in CSV (primo foglio)");
		translator_info bookInfo;
		book.Seek(0, SEEK_SET);
		Check(translator->Identify(&book, NULL, NULL, &bookInfo, kAtomoNativeFormat)
				== B_NO_TRANSLATOR,
			"una cartella ASC2 non si riscrive in nativo: perderebbe dei fogli");
	}

	translator->Release();

	printf("\n%s\n", gFailures == 0 ? "TUTTI I TEST SONO PASSATI" : "ALCUNI TEST SONO FALLITI");
	return gFailures == 0 ? 0 : 1;
}
