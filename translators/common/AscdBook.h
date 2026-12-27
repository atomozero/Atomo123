/*
	AscdBook.h

	Copyright 2026 Andrea Bernardi. MIT license.

	Quello che i tre translator che esportano (CSV, ODS, XLSX) hanno in
	comune quando la sorgente e' un file nativo. Il programma salva i
	propri file come cartella di lavoro "ASC2" (vedi kASCDBook2Magic in
	ui/src/AscdIO.cpp), non come foglio singolo "ASCD": senza leggere
	anche quella, "translate documento.ascd documento.ods AODS" non
	riusciva mai con un file salvato davvero.
*/

#ifndef ASCD_BOOK_H
#define ASCD_BOOK_H

#include <DataIO.h>
#include <string.h>

enum AscdSourceKind { kNotAscd, kAscdSheet, kAscdBook };

// La posizione dello stream resta quella di prima.
inline AscdSourceKind AscdSourceKindOf(BPositionIO* source)
{
	off_t pos = source->Position();
	char magic[4];
	ssize_t read = source->Read(magic, sizeof(magic));
	source->Seek(pos, SEEK_SET);

	if (read != (ssize_t)sizeof(magic))
		return kNotAscd;
	if (memcmp(magic, "ASCD", 4) == 0)
		return kAscdSheet;
	if (memcmp(magic, "ASC2", 4) == 0)
		return kAscdBook;
	return kNotAscd;
}

// Copia in "sheet" il blocco "ASCD" del primo foglio della cartella: gli
// altri fogli non vengono esportati, come fa il programma stesso, che
// esporta solo il foglio attivo.
inline status_t ReadFirstSheetOfBook(BPositionIO* source, BMallocIO* sheet)
{
	char magic[4];
	int32 sheetCount, nameLength, blockLength;

	if (source->Read(magic, sizeof(magic)) != (ssize_t)sizeof(magic)
		|| memcmp(magic, "ASC2", 4) != 0
		|| source->Read(&sheetCount, sizeof(sheetCount)) != (ssize_t)sizeof(sheetCount)
		|| sheetCount < 1
		|| source->Read(&nameLength, sizeof(nameLength)) != (ssize_t)sizeof(nameLength)
		|| nameLength < 0 || nameLength > 255
		|| source->Seek(nameLength, SEEK_CUR) < 0
		|| source->Read(&blockLength, sizeof(blockLength)) != (ssize_t)sizeof(blockLength)
		|| blockLength < 0)
		return B_BAD_DATA;

	// A pezzi: la lunghezza viene dal file e potrebbe essere sbagliata.
	char buffer[4096];
	while (blockLength > 0)
	{
		size_t wanted = blockLength < (int32)sizeof(buffer)
			? (size_t)blockLength : sizeof(buffer);
		ssize_t read = source->Read(buffer, wanted);
		if (read <= 0)
			return B_BAD_DATA;
		if (sheet->Write(buffer, read) != read)
			return B_NO_MEMORY;
		blockLength -= read;
	}

	sheet->Seek(0, SEEK_SET);
	return B_OK;
}

#endif
