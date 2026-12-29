class Main { static function main() { sys.FileSystem.createDirectory("dd"); trace(sys.FileSystem.exists("dd")); sys.FileSystem.deleteDirectory("dd"); } }
