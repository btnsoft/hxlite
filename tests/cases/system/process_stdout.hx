class Main { static function main() { var p = new sys.io.Process("echo", ["hi"]); trace(p.stdout.readLine()); p.close(); } }
