#include "ImageClipboard.h"

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>

#include <sys/stat.h>

namespace
{

bool supported_image_path(NSString *path)
{
	if (!path)
		return false;

	NSString *ext = [[path pathExtension] lowercaseString];
	return [ext isEqualToString:@"png"] ||
		[ext isEqualToString:@"jpg"] ||
		[ext isEqualToString:@"jpeg"];
}

NSString *clipboard_image_directory(const char *sceneFilename)
{
	NSString *base = nil;
	if (sceneFilename && sceneFilename[0])
	{
		NSString *scenePath =
			[NSString stringWithUTF8String:sceneFilename];
		base = [scenePath stringByDeletingLastPathComponent];
	}

	if (!base || [base length] == 0)
	{
		NSArray *paths = NSSearchPathForDirectoriesInDomains(
			NSPicturesDirectory, NSUserDomainMask, YES);
		base = [paths count] ? [paths objectAtIndex:0] : NSTemporaryDirectory();
		base = [base stringByAppendingPathComponent:@"Reanimata Pasted Images"];
	}

	[[NSFileManager defaultManager] createDirectoryAtPath:base
		withIntermediateDirectories:YES attributes:nil error:nil];
	return base;
}

NSString *unique_clipboard_image_path(const char *sceneFilename)
{
	NSString *directory = clipboard_image_directory(sceneFilename);
	NSDateFormatter *formatter = [[NSDateFormatter alloc] init];
	[formatter setDateFormat:@"yyyyMMdd-HHmmss"];
	NSString *stamp = [formatter stringFromDate:[NSDate date]];

	for (int i = 0; i < 1000; i++)
	{
		NSString *filename = i == 0 ?
			[NSString stringWithFormat:@"pasted-image-%@.png", stamp] :
			[NSString stringWithFormat:@"pasted-image-%@-%03d.png", stamp, i];
		NSString *path = [directory stringByAppendingPathComponent:filename];
		if (![[NSFileManager defaultManager] fileExistsAtPath:path])
			return path;
	}

	return [directory stringByAppendingPathComponent:@"pasted-image.png"];
}

std::vector<std::string> image_paths_from_pasteboard(NSPasteboard *pasteboard,
	const char *sceneFilename)
{
	std::vector<std::string> paths;
	if (!pasteboard)
		return paths;

	NSArray *urls = [pasteboard readObjectsForClasses:@[[NSURL class]]
		options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
	for (NSURL *url in urls)
	{
		if (![url isFileURL])
			continue;

		NSString *path = [url path];
		if (!supported_image_path(path))
			continue;

		paths.push_back(std::string([path fileSystemRepresentation]));
	}

	if (!paths.empty())
		return paths;

	NSImage *image = [[NSImage alloc] initWithPasteboard:pasteboard];
	if (!image)
		return paths;

	NSData *tiff = [image TIFFRepresentation];
	if (!tiff)
		return paths;

	NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:tiff];
	if (!rep)
		return paths;

	NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG
		properties:@{}];
	if (!png)
		return paths;

	NSString *path = unique_clipboard_image_path(sceneFilename);
	if ([png writeToFile:path atomically:YES])
		paths.push_back(std::string([path fileSystemRepresentation]));

	return paths;
}

}

namespace Animata
{

std::vector<std::string> getClipboardImagePaths(const char *sceneFilename)
{
	NSPasteboard *pasteboard = [NSPasteboard generalPasteboard];
	return image_paths_from_pasteboard(pasteboard, sceneFilename);
}

std::vector<std::string> getDroppedImagePaths(const char *sceneFilename)
{
	NSPasteboard *pasteboard =
		[NSPasteboard pasteboardWithName:NSPasteboardNameDrag];
	return image_paths_from_pasteboard(pasteboard, sceneFilename);
}

}
