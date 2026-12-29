package cpp;

/** In eval a callable keeps its hxlite function, including its captures. */
@:callable
@:noPackageRestrict
abstract Callable<T>(CallableData<T>) {
    public inline function new(inValue:T) {
        this = inValue;
    }

    public var call(get, never):CallableData<T>;

    inline function get_call():CallableData<T> {
        return this;
    }
}

@:callable
@:noPackageRestrict
typedef CallableData<T> = T;
