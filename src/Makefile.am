EXTRA_DIST = \
	Adapter.cpp \
	Config.cpp \
	Constants.cpp \
	ContentFileIO.cpp \
	ContentIOFactory.cpp \
	ContentMemoryIO.hpp \
	ExivMetadataFilter.cpp \
	Log.cpp \
	MappedTagLibStream.cpp \
	MappedZipArchive.cpp \
	MemoryAreaDetails.cpp \
	MetadataFilter.cpp \
	MetadataFilterFactory.cpp \
	Mp3MetadataFilter.cpp \
	Mp4MetadataFilter.cpp \
	MultipartContentIO.cpp \
	OdfMetadataFilter.cpp \
	OggVorbisMetadataFilter.cpp \
	OpenXmlMetadataFilter.cpp \
	PdfMetadataFilter.cpp \
	RuntimeMetadataFilter.cpp \
	Service.cpp \
	Xaction.cpp

lib_LTLIBRARIES = \
	ecap_adapter_exif.la

noinst_HEADERS = \
	Config.hpp \
	Constants.hpp \
	ContentFileIO.hpp \
	ContentIO.hpp \
	ContentIOFactory.hpp \
	ContentMemoryIO.hpp \
	ExivMetadataFilter.hpp \
	Log.hpp \
	MappedTagLibStream.hpp \
	MappedZipArchive.hpp \
	MemoryAreaDetails.hpp \
	MetadataFilter.hpp \
	MetadataFilterFactory.hpp \
	Mp3MetadataFilter.hpp \
	Mp4MetadataFilter.hpp \
	MultipartContentIO.hpp \
	OdfMetadataFilter.hpp \
	OggVorbisMetadataFilter.hpp \
	OpenXmlMetadataFilter.hpp \
	PdfMetadataFilter.hpp \
	RuntimeMetadataFilter.hpp \
	Service.hpp \
	Xaction.hpp \
	\
	autoconf.h

ecap_adapter_exif_la_SOURCES = \
	Adapter.cpp \
	Config.cpp \
	Constants.cpp \
	ContentFileIO.cpp \
	ContentIOFactory.cpp \
	ContentMemoryIO.cpp \
	ExivMetadataFilter.cpp \
	MemoryAreaDetails.cpp \
	MetadataFilter.cpp \
	MetadataFilterFactory.cpp \
	Mp3MetadataFilter.cpp \
	Mp4MetadataFilter.cpp \
	MultipartContentIO.cpp \
	OdfMetadataFilter.cpp \
	OggVorbisMetadataFilter.cpp \
	OpenXmlMetadataFilter.cpp \
	PdfMetadataFilter.cpp \
	RuntimeMetadataFilter.cpp \
	Log.cpp \
	MappedTagLibStream.cpp \
	MappedZipArchive.cpp \
	Service.cpp \
	Xaction.cpp
ecap_adapter_exif_la_LDFLAGS = -module -version-info @LIBADAPTER_CURRENT@:@LIBADAPTER_REVISION@:@LIBADAPTER_AGE@
ecap_adapter_exif_la_LIBADD = $(libecap_LIBS) $(libexiv2_LIBS) $(taglib_LIBS) $(libzip_LIBS) $(podofo_LIBS)

DISTCLEANFILES = \
        autoconf.h

AM_CPPFLAGS = -I$(top_srcdir)/src $(libecap_CFLAGS) $(libecap_CFLAGS) $(taglib_CFLAGS) $(libzip_CFLAGS) $(podofo_CFLAGS)
