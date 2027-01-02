ObjC.import('Foundation');
for (const path of ['/', '/Applications', '/System', '/System/Volumes/Data', '/System/Volumes/Data/Users', '/System/Volumes/Preboot', '/usr/local', '/dev']) {
  const url = $.NSURL.fileURLWithPath(path);
  const ask = (from, key) => { const value = Ref(); from.getResourceValueForKeyError(value, key, $()); return value[0]; };
  const text = v => v && v.js !== undefined ? String(v.isKindOfClass($.NSURL) ? v.path.js : v.description.js) : 'nil';
  for (const key of ['NSURLVolumeURLKey', 'NSURLParentDirectoryURLKey', 'NSURLIsVolumeKey', 'NSURLVolumeNameKey', 'NSURLVolumeIsRootFileSystemKey', 'NSURLFileResourceIdentifierKey', 'NSURLVolumeIdentifierKey'])
    console.log(path, key, text(ask(url, key)));
  const mark = url.bookmarkDataWithOptionsIncludingResourceValuesForKeysRelativeToURLError(0, $(), $(), $());
  console.log(path, 'bookmark', mark.length);
}
