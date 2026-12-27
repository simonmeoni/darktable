/*
    This file is part of darktable,
    Copyright (C) 2026 darktable developers.

    darktable is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    darktable is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with darktable.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "gui/app/export/export_check.h"
#include "imageio/imageio_jpeg.h"
#include "imageio/imageio_png.h"

#include <glib/gstdio.h>
#include <string.h>
#include <tiffio.h>

/* ---- reading again ---- */

char *dt_app_export_checksum(const void *pixels,
                             const int width,
                             const int height,
                             const int bpp)
{
  // the fourth value is not written, and holds anything
  const size_t bytes = bpp / 8;
  uint8_t *row = g_malloc(3 * bytes * width);
  GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
  for(int y = 0; y < height; y++)
  {
    const uint8_t *in = (const uint8_t *)pixels + 4 * bytes * width * y;
    for(int x = 0; x < width; x++) memcpy(row + 3 * bytes * x, in + 4 * bytes * x, 3 * bytes);
    g_checksum_update(sum, row, 3 * bytes * width);
  }
  char *text = g_strdup(g_checksum_get_string(sum));
  g_checksum_free(sum);
  g_free(row);
  return text;
}

static char *_read_tiff(const char *path,
                        const int width,
                        const int height,
                        GChecksum *sum)
{
#ifdef _WIN32
  wchar_t *wide = g_utf8_to_utf16(path, -1, NULL, NULL, NULL);
  TIFF *tiff = TIFFOpenW(wide, "r");
  g_free(wide);
#else
  TIFF *tiff = TIFFOpen(path, "r");
#endif
  if(!tiff) return g_strdup("not a TIFF file");
  uint32_t w = 0, h = 0;
  uint16_t bits = 0, samples = 0;
  TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &w);
  TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &h);
  TIFFGetField(tiff, TIFFTAG_BITSPERSAMPLE, &bits);
  TIFFGetField(tiff, TIFFTAG_SAMPLESPERPIXEL, &samples);
  char *problem = NULL;
  if(w != width || h != height || bits != 16 || samples != 3)
    problem = g_strdup_printf("%ux%u, %u bits, %u values instead of %dx%d", w, h, bits, samples,
                              width, height);
  uint8_t *row = g_malloc(TIFFScanlineSize(tiff));
  for(int y = 0; y < height && !problem; y++)
    if(TIFFReadScanline(tiff, row, y, 0) < 0)
      problem = g_strdup_printf("row %d cannot be read", y);
    else
      g_checksum_update(sum, row, (size_t)6 * width);
  g_free(row);
  TIFFClose(tiff);
  return problem;
}

static char *_read_png(const char *path,
                       const int width,
                       const int height,
                       GChecksum *sum)
{
  dt_imageio_png_t png;
  if(!dt_imageio_png_read_header(path, &png)) return g_strdup("not a PNG file");
  const size_t size = png_get_rowbytes(png.png_ptr, png.info_ptr) * png.height;
  if(png.width != width || png.height != height || size != (size_t)3 * width * height)
  {
    char *problem = g_strdup_printf("%dx%d instead of %dx%d", png.width, png.height, width, height);
    fclose(png.f);
    png_destroy_read_struct(&png.png_ptr, &png.info_ptr, NULL);
    return problem;
  }
  uint8_t *pixels = g_malloc(size);
  const gboolean read = dt_imageio_png_read_image(&png, pixels);
  if(read) g_checksum_update(sum, pixels, size);
  g_free(pixels);
  return read ? NULL : g_strdup("the picture cannot be read to its end");
}

static char *_read_jpeg(const char *path,
                        const int width,
                        const int height)
{
  // libjpeg fills with gray what is missing at the end, and says nothing
  uint8_t end[2] = { 0 };
  FILE *f = g_fopen(path, "rb");
  if(!f) return g_strdup("not a JPEG file");
  const gboolean whole = !fseek(f, -2, SEEK_END) && fread(end, 1, 2, f) == 2
                         && end[0] == 0xff && end[1] == 0xd9;
  fclose(f);
  if(!whole) return g_strdup("the end of the JPEG file is missing");
  dt_imageio_jpeg_t jpeg;
  if(dt_imageio_jpeg_read_header(path, &jpeg)) return g_strdup("not a JPEG file");
  if(jpeg.width != width || jpeg.height != height)
  {
    char *problem = g_strdup_printf("%dx%d instead of %dx%d", jpeg.width, jpeg.height, width, height);
    jpeg_destroy_decompress(&jpeg.dinfo);
    fclose(jpeg.f);
    return problem;
  }
  uint8_t *pixels = g_malloc((size_t)4 * width * height);
  const gboolean read = !dt_imageio_jpeg_read(&jpeg, pixels);
  g_free(pixels);
  return read ? NULL : g_strdup("the picture cannot be read to its end");
}

gboolean dt_app_export_check(const char *path,
                             const dt_app_export_format_t format,
                             const int width,
                             const int height,
                             const char *checksum,
                             char **detail)
{
  GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
  const gboolean lossy = format == DT_APP_EXPORT_JPEG95 || format == DT_APP_EXPORT_JPEG85;
  *detail = lossy ? _read_jpeg(path, width, height)
    : format == DT_APP_EXPORT_PNG ? _read_png(path, width, height, sum)
    : _read_tiff(path, width, height, sum);
  if(!*detail && !lossy && checksum && strcmp(checksum, g_checksum_get_string(sum)))
    *detail = g_strdup("the pixels read are not those that were written");
  g_checksum_free(sum);
  return !*detail;
}

/* ---- the place ---- */

static const char *_find(const char *from,
                         const char *end,
                         const char *what)
{
  const size_t length = strlen(what);
  for(; from && from + length <= end; from++)
  {
    from = memchr(from, what[0], end - from - length + 1);
    if(!from) return NULL;
    if(!memcmp(from, what, length)) return from;
  }
  return NULL;
}

gboolean dt_app_export_may_say_place(const char *path)
{
  static const char *const words[] =
    { "GPSL", "GPSA", "GPSI", "GPSD", "GPSP", "LocationCreated", "LocationShown", "photoshop:City",
      "photoshop:State", "photoshop:Country", "Iptc4xmpCore:Location", "Iptc4xmpCore:CountryCode",
      "HasExtendedXMP" };
  GMappedFile *file = g_mapped_file_new(path, FALSE, NULL);
  if(!file) return TRUE;
  const char *begin = g_mapped_file_get_contents(file);
  const char *end = begin + g_mapped_file_get_length(file);
  // darktable writes the EXIF first, with the place, then all of it again
  // without, XMP included: no XMP, no second time
  gboolean may = TRUE;
  for(const char *xmp = _find(begin, end, "<x:xmpmeta"); xmp; xmp = _find(xmp, end, "<x:xmpmeta"))
  {
    const char *last = _find(xmp, end, "</x:xmpmeta>");
    may = !last;
    for(int i = 0; i < G_N_ELEMENTS(words) && !may; i++) may = _find(xmp, last, words[i]) != NULL;
    if(may) break;
    xmp = last;
  }
  g_mapped_file_unref(file);
  return may;
}

/* ---- the name of the document ---- */

gboolean dt_app_export_hide_path(const char *path)
{
  GMappedFile *file = g_mapped_file_new(path, FALSE, NULL);
  if(!file) return FALSE;
  const guint8 *data = (const guint8 *)g_mapped_file_get_contents(file);
  const size_t size = g_mapped_file_get_length(file);
  FILE *out = g_fopen(path, "r+b");
  // little endian, not BigTIFF: that is how darktable makes them
  gboolean ok = out && size > 8 && !memcmp(data, "II*\0", 4);
#define LE(at, n) ((n) == 2 ? (guint32)(data[at] | data[(at) + 1] << 8) \
                   : data[at] | data[(at) + 1] << 8 | data[(at) + 2] << 16 | (guint32)data[(at) + 3] << 24)
  const size_t first = ok ? LE(4, 4) : 0;
  ok = ok && first + 2 <= size && first + 2 + 12 * (size_t)LE(first, 2) <= size;
  const int entries = ok ? LE(first, 2) : 0;
  for(int i = 0; i < entries && ok; i++)
  {
    const size_t at = first + 2 + 12 * i;
    if(LE(at, 2) != TIFFTAG_DOCUMENTNAME) continue;
    // one byte, a zero
    static const guint8 empty[] = { 1, 0, 0, 0, 0, 0, 0, 0 };
    ok = !fseek(out, at + 4, SEEK_SET) && fwrite(empty, sizeof(empty), 1, out) == 1;
  }
#undef LE
  // the text itself, there and where another writer may have left it
  const size_t length = strlen(path);
  guint8 *zeros = g_malloc0(length);
  const char *begin = (const char *)data, *end = begin + size;
  for(const char *found = ok ? _find(begin, end, path) : NULL; found && ok;
      found = _find(found + 1, end, path))
    ok = !fseek(out, found - begin, SEEK_SET) && fwrite(zeros, length, 1, out) == 1;
  g_free(zeros);
  if(out && fclose(out)) ok = FALSE;
  g_mapped_file_unref(file);
  return ok;
}

/* ---- title and author ---- */

static GString *_packet(const char *title,
                        const char *author)
{
  // read-only: no room is kept for later changes
  GString *xmp = g_string_new("<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>"
                              "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF"
                              " xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                              "<rdf:Description rdf:about=\"\""
                              " xmlns:dc=\"http://purl.org/dc/elements/1.1/\">");
  char *text = g_markup_escape_text(title ? title : "", -1);
  if(text[0])
    g_string_append_printf(xmp, "<dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">%s</rdf:li>"
                                "</rdf:Alt></dc:title>", text);
  g_free(text);
  text = g_markup_escape_text(author ? author : "", -1);
  if(text[0])
    g_string_append_printf(xmp, "<dc:creator><rdf:Seq><rdf:li>%s</rdf:li></rdf:Seq></dc:creator>",
                           text);
  g_free(text);
  return g_string_append(xmp, "</rdf:Description></rdf:RDF></x:xmpmeta><?xpacket end=\"r\"?>");
}

static uint32_t _crc(const uint8_t *data,
                     const size_t size)
{
  uint32_t crc = 0xffffffff;
  for(size_t i = 0; i < size; i++)
  {
    crc ^= data[i];
    for(int k = 0; k < 8; k++) crc = crc & 1 ? 0xedb88320 ^ (crc >> 1) : crc >> 1;
  }
  return ~crc;
}

static void _append_be32(GString *text,
                         const uint32_t value)
{
  for(int shift = 24; shift >= 0; shift -= 8) g_string_append_c(text, (char)(value >> shift));
}

// a piece of a JPEG or of a PNG, put where such a piece may be
static gboolean _insert(const char *path,
                        const GString *piece,
                        const size_t at)
{
  char *file = NULL;
  gsize size = 0;
  if(!g_file_get_contents(path, &file, &size, NULL) || size < at)
  {
    g_free(file);
    return FALSE;
  }
  FILE *f = g_fopen(path, "wb");
  gboolean ok = f && fwrite(file, 1, at, f) == at && fwrite(piece->str, 1, piece->len, f) == piece->len
                && fwrite(file + at, 1, size - at, f) == size - at;
  if(f && fclose(f)) ok = FALSE;
  g_free(file);
  return ok;
}

gboolean dt_app_export_sign(const char *path,
                            const dt_app_export_format_t format,
                            const char *title,
                            const char *author)
{
  if(!(title && title[0]) && !(author && author[0])) return TRUE;
  GString *xmp = _packet(title, author);
  gboolean ok = FALSE;
  if(format == DT_APP_EXPORT_TIFF16)
  {
#ifdef _WIN32
    wchar_t *wide = g_utf8_to_utf16(path, -1, NULL, NULL, NULL);
    TIFF *tiff = TIFFOpenW(wide, "r+");
    g_free(wide);
#else
    TIFF *tiff = TIFFOpen(path, "r+");
#endif
    ok = tiff && TIFFSetField(tiff, TIFFTAG_XMLPACKET, (uint32_t)xmp->len, xmp->str)
         && TIFFRewriteDirectory(tiff);
    if(tiff) TIFFClose(tiff);
  }
  else if(format == DT_APP_EXPORT_PNG)
  {
    // name, not compressed, no language: "iTXt" of the XMP specification
    static const char head[] = "iTXtXML:com.adobe.xmp\0\0\0\0";
    GString *data = g_string_new_len(head, sizeof(head) - 1);
    g_string_append_len(data, xmp->str, xmp->len);
    GString *piece = g_string_new(NULL);
    _append_be32(piece, data->len - 4);
    g_string_append_len(piece, data->str, data->len);
    _append_be32(piece, _crc((const uint8_t *)data->str, data->len));
    // after the signature and IHDR
    ok = _insert(path, piece, 8 + 25);
    g_string_free(piece, TRUE);
    g_string_free(data, TRUE);
  }
  else
  {
    static const char head[] = "http://ns.adobe.com/xap/1.0/"; // with its final zero
    const size_t size = 2 + sizeof(head) + xmp->len;
    if(size <= 0xffff)
    {
      GString *piece = g_string_new("\xff\xe1");
      g_string_append_c(piece, (char)(size >> 8));
      g_string_append_c(piece, (char)size);
      g_string_append_len(piece, head, sizeof(head));
      g_string_append_len(piece, xmp->str, xmp->len);
      // after JFIF, that has to be the first one
      uint8_t begin[6] = { 0 };
      FILE *f = g_fopen(path, "rb");
      const gboolean read = f && fread(begin, 1, 6, f) == 6;
      if(f) fclose(f);
      if(read)
        ok = _insert(path, piece, begin[3] == 0xe0 ? 4 + 256 * begin[4] + begin[5] : 2);
      g_string_free(piece, TRUE);
    }
  }
  g_string_free(xmp, TRUE);
  return ok;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
