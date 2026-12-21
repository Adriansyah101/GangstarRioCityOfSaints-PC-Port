exit                    v  i      C
abort                   v  -      C
__assert_rtn            v  iiii
getenv                  i  i
system                  i  i
sleep                   i  i
usleep                  i  i
alarm                   i  i
getpid                  i  -
getuid                  i  -      =h_getuid
geteuid                 i  -      =h_getuid
getgid                  i  -      =h_getuid
getegid                 i  -      =h_getuid
getpwuid                i  i
gethostname             i  ii
signal                  i  ii
sigaction               i  iii
__error                 i  -      C
sched_yield             i  -      =h_sched_yield
sched_get_priority_min  i  i      =h_zero1
sched_get_priority_max  i  i      =h_zero1

malloc                  i  i      =malloc
calloc                  i  ii     =calloc
realloc                 i  ii     =realloc
free                    v  i      =free
memchr                  i  iii    =memchr
memcmp                  i  iii    =memcmp
memcpy                  i  iii    =memcpy
memmove                 i  iii    =memmove
memset                  i  iii    =memset
__memcpy_chk            i  iiii
__memmove_chk           i  iiii
__memset_chk            i  iiii
memset_pattern16        v  iii
bzero                   v  ii

strlen                  i  i      =strlen
strcmp                  i  ii     =strcmp
strncmp                 i  iii    =strncmp
strcpy                  i  ii     =strcpy
strncpy                 i  iii    =strncpy
strcat                  i  ii     =strcat
strchr                  i  ii     =strchr
strrchr                 i  ii     =strrchr
strstr                  i  ii     =strstr
strpbrk                 i  ii     =strpbrk
strcspn                 i  ii     =strcspn
strtok                  i  ii     =strtok
strtol                  i  iii    =strtol
strtoul                 i  iii    =strtoul
strtoll                 l  iii    =strtoll
strtod                  d  ii     =strtod
atoi                    i  i      =atoi
atol                    i  i      =atol
atof                    d  i      =atof
__strcpy_chk            i  iii
__strcat_chk            i  iii
strlcpy                 i  iii
strlcat                 i  iii
strcasecmp              i  ii
strncasecmp             i  iii
strdup                  i  i
strtok_r                i  iii
strerror                i  i
strerror_r              i  iii
basename                i  i
__maskrune              i  ii
__tolower               i  i
__toupper               i  i

rand                    i  -
srand                   v  i
qsort                   v  iiii   C

printf                  i  i+
vprintf                 i  ii
fprintf                 i  ii+
vfprintf                i  iii
sprintf                 i  ii+
snprintf                i  iii+
vsnprintf               i  iiii
__sprintf_chk           i  iiii+
sscanf                  i  ii+
puts                    i  i
putchar                 i  i
fopen                   i  ii
fclose                  i  i
fread                   i  iiii
fwrite                  i  iiii
fseek                   i  iii
ftell                   i  i
rewind                  v  i
feof                    i  i
ferror                  i  i
fflush                  i  i
fgets                   i  iii
fputc                   i  ii
fputs                   i  ii
fileno                  i  i
setvbuf                 i  iiii
remove                  i  i

open                    i  ii+
close                   i  i
read                    i  iii
write                   i  iii
lseek                   l  ili
fcntl                   i  ii+
ioctl                   i  ii+
stat                    i  ii
fstat                   i  ii
statfs                  i  ii
chdir                   i  i

time                    i  i
gettimeofday            i  ii
localtime               i  i
localtime_r             i  ii
gmtime_r                i  ii
mach_absolute_time      l  -
mach_timebase_info      i  i

__divsi3                i  ii
__modsi3                i  ii
__udivsi3               i  ii
__umodsi3               i  ii
__divdi3                l  ll
__udivdi3               l  ll
__umoddi3               l  ll
__fixdfdi               l  d
__fixunsdfdi            l  d
__floatdidf             d  l
__floatundidf           d  l

acos                    d  d      =acos
asin                    d  d      =asin
atan                    d  d      =atan
atan2                   d  dd     =atan2
cos                     d  d      =cos
sin                     d  d      =sin
tan                     d  d      =tan
exp                     d  d      =exp
log                     d  d      =log
log2                    d  d      =log2
pow                     d  dd     =pow
fmod                    d  dd     =fmod
ceil                    d  d      =ceil
floor                   d  d      =floor
fmax                    d  dd     =fmax
fmin                    d  dd     =fmin
ldexp                   d  di     =ldexp
acosf                   f  f      =acosf
cosf                    f  f      =cosf
sinf                    f  f      =sinf
ceilf                   f  f      =ceilf
floorf                  f  f      =floorf

objc_msgSend            raw
objc_msgSend_stret      raw
objc_msgSendSuper2      raw
objc_sync_enter         i  i
objc_sync_exit          i  i
class_getSuperclass     i  i
object_getClass         i  i
sel_registerName        i  i
class_getInstanceMethod i  ii
class_addMethod         i  iiii
objc_getProperty        i  iiii
objc_setProperty        v  iiiiii
objc_copyStruct         v  iiiii
objc_enumerationMutation v i

NSLog                   v  i+
NSSearchPathForDirectoriesInDomains i iii
NSHomeDirectory         i  -
NSClassFromString       i  i

CFRelease               v  i
CFStringGetCString      i  iiii
CFArrayCreateMutable    i  iii
CFRunLoopRunInMode      i  ili

_ZNSsC1Ev               i  i
_ZNSsC1EPKcRKSaIcE      i  iii
_ZNSsC1EPKcmRKSaIcE     i  iiii
_ZNSsC1ERKSs            i  ii
_ZNSsD1Ev               v  i
_ZNSsaSERKSs            i  ii
_ZNSsaSEPKc             i  ii
_ZNSs6assignEPKc        i  ii
_ZNSs6assignEPKcm       i  iii
_ZNSs6assignERKSsmm     i  iiii
_ZNKSs5c_strEv          i  i
_ZNKSs4sizeEv           i  i
_ZNKSs6lengthEv         i  i      =h_ZNKSs4sizeEv
_ZNKSsixEm              i  ii
_ZNSs2atEm              i  ii
_ZNKSs9_M_ibeginEv      i  i
_ZNKSs7_M_iendEv        i  i
_ZNSs4_Rep10_M_destroyERKSaIcE v ii
_ZNSs4_Rep9_S_createEmmRKSaIcE i iii
_ZNSs5clearEv           v  i
_ZNSs7reserveEm         v  ii
_ZNSs6appendEPKc        i  ii
_ZNSs6appendEPKcm       i  iii
_ZNSs6appendERKSs       i  ii
_ZNSs6appendERKSsmm     i  iiii
_ZNSs6appendEmc         i  iii
_ZNSs7replaceEN9__gnu_cxx17__normal_iteratorIPcSsEES2_PKcS4_ i iiiii
_ZNKSs4findEPKcm        i  iii
_ZNKSs4findEcm          i  iii
_ZNKSs13find_first_ofEPKcm i iii
_ZNKSs7compareERKSs     i  ii
_ZNKSs7compareEPKc      i  ii
_ZNKSs6substrEmm        v  iiii
_ZNSaIcEC1Ev            v  i      =h_alloc_noop
_ZNSaIcED1Ev            v  i      =h_alloc_noop

_ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base  i i
_ZSt18_Rb_tree_incrementPKSt18_Rb_tree_node_base i i =h_ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base
_ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base  i i
_ZSt18_Rb_tree_decrementPKSt18_Rb_tree_node_base i i =h_ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base
_ZSt29_Rb_tree_insert_and_rebalancebPSt18_Rb_tree_node_baseS0_RS_ v iiii
_ZSt28_Rb_tree_rebalance_for_erasePSt18_Rb_tree_node_baseRS_ i ii
_ZNSt15_List_node_base4hookEPS_ v ii
_ZNSt15_List_node_base6unhookEv v i
_ZNSt15_List_node_base8transferEPS_S0_ v iii
__cxa_atexit            i  iii
__cxa_guard_acquire     i  i
__cxa_guard_release     v  i
__cxa_guard_abort       v  i
__cxa_pure_virtual      v  -      C
_ZSt9terminatev         v  -      C
_ZNSt8ios_base4InitC1Ev v  i
_ZNSt8ios_base4InitD1Ev v  i      =h_ZNSt8ios_base4InitC1Ev

pthread_mutex_init      i  ii
pthread_mutex_destroy   i  i
pthread_mutex_lock      i  i
pthread_mutex_trylock   i  i
pthread_mutex_unlock    i  i
pthread_mutexattr_init  i  i
pthread_mutexattr_destroy i i
pthread_mutexattr_settype i ii
pthread_cond_init       i  ii
pthread_cond_destroy    i  i
pthread_cond_signal     i  i
pthread_cond_broadcast  i  i
pthread_cond_wait       i  ii
pthread_cond_timedwait  i  iii
pthread_attr_init       i  i
pthread_attr_destroy    i  i
pthread_attr_setstacksize i ii
pthread_attr_setdetachstate i ii
pthread_key_create      i  ii
pthread_key_delete      i  i
pthread_getspecific     i  i
pthread_setspecific     i  ii
pthread_equal           i  ii
pthread_create          i  iiii
pthread_self            i  -
pthread_join            i  ii
pthread_exit            v  i
pthread_cancel          i  i
pthread_testcancel      v  -
pthread_setcanceltype   i  ii
pthread_kill            i  ii
pthread_getschedparam   i  iii
pthread_setschedparam   i  iii

_Unwind_SjLj_Register   v  i      C
_Unwind_SjLj_Unregister v  i      C
_Unwind_SjLj_Resume     v  i      C
__cxa_begin_catch       i  i      C
__cxa_end_catch         v  -      C
__cxa_rethrow           v  -      C
__cxa_call_unexpected   v  i      C
objc_begin_catch        i  i      C
objc_end_catch          v  -      C
_ZSt17__throw_bad_allocv v -      C
_ZSt19__throw_logic_errorPKc v i  C
_ZSt20__throw_length_errorPKc v i C
_ZSt20__throw_out_of_rangePKc v i C
_ZNSt13runtime_errorD2Ev v i

longjmp                 raw
siglongjmp              raw

UIApplicationMain       i  iiii
sysctlbyname            i  iiiii
sysctl                  i  iiiiii
uname                   i  i

CGRectGetMinX           f  R
CGRectGetMinY           f  R
CGRectGetWidth          f  R
CGRectGetHeight         f  R
CGRectIsEmpty           i  R
CGRectInset             v  iRff
CGRectOffset            v  iRff
CGAffineTransformMakeRotation v if
CGAffineTransformScale  v  iTff
CGColorSpaceCreateDeviceRGB i -
CGColorSpaceRelease     v  i
CGImageGetWidth         i  i
CGImageGetHeight        i  i
CGContextSaveGState     v  i
CGContextRestoreGState  v  i
CGContextTranslateCTM   v  iff
CGContextScaleCTM       v  iff
CGContextSetLineWidth   v  if
CGContextSetFillColor   v  ii
CGContextSetStrokeColor v  ii
CGContextSetStrokeColorSpace v ii
CGContextBeginPath      v  i
CGContextClosePath      v  i
CGContextMoveToPoint    v  iff
CGContextAddRect        v  iR
CGContextAddArcToPoint  v  ifffff
CGContextFillRect       v  iR
CGContextFillPath       v  i
CGContextStrokeLineSegments v iii
CGContextDrawImage      v  iRi
UIGraphicsBeginImageContext v S
UIGraphicsGetCurrentContext i -
UIGraphicsGetImageFromCurrentImageContext i -
UIGraphicsEndImageContext v -

CFBundleGetMainBundle   i  -
CFBundleGetValueForInfoDictionaryKey i ii
CFBundleCopyBundleURL   i  i
CFURLCopyFileSystemPath i  ii
ABPersonComparePeopleByName i -      C

CC_MD5                  i  iii
CCCrypt                 raw

glActiveTexture                        v  i
glAttachShader                         v  ii
glBindBuffer                           v  ii
glBindFramebuffer                      v  ii
glBindFramebufferOES                   v  ii        =h_glBindFramebuffer
glBindRenderbuffer                     v  ii
glBindRenderbufferOES                  v  ii        =h_glBindRenderbuffer
glBindTexture                          v  ii
glBlendColor                           v  ffff
glBlendEquation                        v  i
glBlendFunc                            v  ii
glBufferData                           v  iiii
glBufferSubData                        v  iiii
glCheckFramebufferStatus               i  i
glCheckFramebufferStatusOES            i  i         =h_glCheckFramebufferStatus
glClear                                v  i
glClearColor                           v  ffff
glClearDepthf                          v  f
glClearStencil                         v  i
glColorMask                            v  iiii
glCompileShader                        v  i
glCompressedTexImage2D                 v  iiiiiiii
glCompressedTexSubImage2D              v  iiiiiiiii
glCopyTexSubImage2D                    v  iiiiiiii
glCreateProgram                        i  -
glCreateShader                         i  i
glCullFace                             v  i
glDeleteBuffers                        v  ii
glDeleteFramebuffers                   v  ii
glDeleteFramebuffersOES                v  ii        =h_glDeleteFramebuffers
glDeleteProgram                        v  i
glDeleteRenderbuffers                  v  ii
glDeleteRenderbuffersOES               v  ii        =h_glDeleteRenderbuffers
glDeleteShader                         v  i
glDeleteTextures                       v  ii
glDepthFunc                            v  i
glDepthMask                            v  i
glDepthRangef                          v  ff
glDisable                              v  i
glDisableVertexAttribArray             v  i
glDiscardFramebufferEXT                v  iii
glDrawArrays                           v  iii
glDrawElements                         v  iiii
glEnable                               v  i
glEnableVertexAttribArray              v  i
glFinish                               v  -
glFlush                                v  -
glFramebufferRenderbuffer              v  iiii
glFramebufferRenderbufferOES           v  iiii      =h_glFramebufferRenderbuffer
glFramebufferTexture2D                 v  iiiii
glFrontFace                            v  i
glGenBuffers                           v  ii
glGenFramebuffers                      v  ii
glGenFramebuffersOES                   v  ii        =h_glGenFramebuffers
glGenRenderbuffers                     v  ii
glGenRenderbuffersOES                  v  ii        =h_glGenRenderbuffers
glGenTextures                          v  ii
glGenerateMipmap                       v  i
glGetActiveAttrib                      v  iiiiiii
glGetActiveUniform                     v  iiiiiii
glGetAttribLocation                    i  ii
glGetError                             i  -
glGetFloatv                            v  ii
glGetIntegerv                          v  ii
glGetProgramInfoLog                    v  iiii
glGetProgramiv                         v  iii
glGetRenderbufferParameterivOES        v  iii       =h_glGetRenderbufferParameteriv
glGetShaderInfoLog                     v  iiii
glGetShaderSource                      v  iiii
glGetShaderiv                          v  iii
glGetString                            i  i
glGetUniformLocation                   i  ii
glLineWidth                            v  f
glLinkProgram                          v  i
glMapBufferOES                         i  ii
glPixelStorei                          v  ii
glPolygonOffset                        v  ff
glReadPixels                           v  iiiiiii
glRenderbufferStorage                  v  iiii
glRenderbufferStorageMultisampleAPPLE  v  iiiii
glRenderbufferStorageOES               v  iiii      =h_glRenderbufferStorage
glResolveMultisampleFramebufferAPPLE   v  -
glSampleCoverage                       v  fi
glScissor                              v  iiii
glShaderSource                         v  iiii
glStencilFunc                          v  iii
glStencilMask                          v  i
glStencilOp                            v  iii
glTexImage2D                           v  iiiiiiiii
glTexParameterf                        v  iif
glTexParameteri                        v  iii
glTexSubImage2D                        v  iiiiiiiii
glUniform1f                            v  if
glUniform1fv                           v  iii
glUniform1i                            v  ii
glUniform1iv                           v  iii
glUniform2fv                           v  iii
glUniform2iv                           v  iii
glUniform3fv                           v  iii
glUniform3iv                           v  iii
glUniform4fv                           v  iii
glUniform4iv                           v  iii
glUniformMatrix4fv                     v  iiii
glUnmapBufferOES                       i  i
glUseProgram                           v  i
glVertexAttrib4f                       v  iffff
glVertexAttribPointer                  v  iiiiii
glViewport                             v  iiii

getifaddrs              i  i
freeifaddrs             v  i
socket                  i  iii
_ZNSs6assignERKSs       i  ii
_ZNSsC1ERKSsmm          i  iiii
_ZNSs12_M_leak_hardEv   v  i
_ZNSs6insertEmPKcm      i  iiii
_ZNSs6resizeEmc         v  iii
_ZNSs7replaceEmmPKcm    i  iiiii
_ZNKSs4findEPKcmm       i  iiii
_ZNKSs7compareEmmRKSsmm i  iiiiii
wcslen                  i  i
wcscpy                  i  ii
wcscmp                  i  ii
wmemchr                 i  iii
wmemcmp                 i  iii
wmemcpy                 i  iii
wmemmove                i  iii
NSTemporaryDirectory    i  -

_ZNSt8ios_baseC2Ev      i  i
_ZNSt8ios_baseD2Ev      i  i
_ZNSt9basic_iosIcSt11char_traitsIcEE4initEPSt15basic_streambufIcS1_E v ii
_ZNSt9basic_iosIcSt11char_traitsIcEE5clearESt12_Ios_Iostate v ii
_ZNKSt9basic_iosIcSt11char_traitsIcEE5widenEc i ii
_ZNSt6localeC1Ev        i  i
_ZNSt6localeC1ERKS_     i  ii
_ZNSt6localeD1Ev        i  i
_ZSt9use_facetISt5ctypeIcEERKT_RKSt6locale i i
_ZNSt15basic_stringbufIcSt11char_traitsIcESaIcEE7_M_syncEPcmm v iiii
_ZNKSt15basic_stringbufIcSt11char_traitsIcESaIcEE3strEv v ii
_ZNKSt13basic_filebufIcSt11char_traitsIcEE7is_openEv i i
_ZNSt15basic_streambufIcSt11char_traitsIcEE4syncEv raw
_ZNSt15basic_streambufIcSt11char_traitsIcEE5imbueERKSt6locale raw
_ZNSt15basic_streambufIcSt11char_traitsIcEE5uflowEv raw
_ZNSt15basic_streambufIcSt11char_traitsIcEE6xsgetnEPci raw
_ZNSt15basic_streambufIcSt11char_traitsIcEE6xsputnEPKci raw
_ZNSt18basic_stringstreamIcSt11char_traitsIcESaIcEEC1ESt13_Ios_Openmode i ii
_ZNSt18basic_stringstreamIcSt11char_traitsIcESaIcEED1Ev i i
_ZNSt13basic_fstreamIcSt11char_traitsIcEEC1Ev i i
_ZNSt13basic_fstreamIcSt11char_traitsIcEED1Ev i i
_ZNSt13basic_fstreamIcSt11char_traitsIcEE4openEPKcSt13_Ios_Openmode v iii
_ZNSt13basic_fstreamIcSt11char_traitsIcEE5closeEv v i
_ZSt16__ostream_insertIcSt11char_traitsIcEERSt13basic_ostreamIT_T0_ES6_PKS3_i i iii
_ZNSolsEi               i  ii
_ZNSo9_M_insertImEERSoT_ i ii
_ZNSo9_M_insertIdEERSoT_ i id
_ZNSi6sentryC1ERSib     i  iii
_ZNSirsERi              i  ii
_ZNSi10_M_extractIfEERSiRT_ i ii
_ZStrsIcSt11char_traitsIcESaIcEERSt13basic_istreamIT_T0_ES7_RSbIS4_S5_T1_E i ii
_ZNSi4readEPci          i  iii
_ZNSi5seekgExSt12_Ios_Seekdir i ili
_ZNSi5tellgEv           v  ii
_ZNSiD1Ev               raw
_ZNSiD0Ev               raw
_ZTv0_n12_NSiD1Ev       raw
_ZTv0_n12_NSiD0Ev       raw

fmaxf                   f  ff     =fmaxf
fminf                   f  ff     =fminf
fmodf                   f  ff     =fmodf
asinf                   f  f      =asinf
log10                   d  d      =log10
strncat                 i  iii    =strncat
__divmodsi4             i  iii
__moddi3                l  ll
__fixsfdi               l  f
__floatdisf             f  l
__stack_chk_fail        v  -      C
getpagesize             i  -
gmtime                  i  i
mktime                  i  i
mkdir                   i  ii
opendir                 i  i
readdir                 i  i
closedir                i  i
ftruncate               i  il
pread                   i  iiil
mmap                    i  iiiiil
munmap                  i  ii
msync                   i  iii
if_nametoindex          i  i
_ZnamRKSt9nothrow_t     i  ii
_dyld_register_func_for_add_image v i
objc_getClass           i  i
class_respondsToSelector i ii
class_getInstanceSize   i  i
class_getIvarLayout     i  i
class_getInstanceVariable i ii
ivar_getName            i  i
ivar_getOffset          i  i
object_setIvar          v  iii
SCNetworkReachabilityCreateWithAddress i ii
SCNetworkReachabilityGetFlags i ii
AudioSessionInitialize  i  iiii
AudioSessionSetActive   i  i
AudioSessionSetProperty i  iii
AudioSessionGetProperty i  iii
AudioComponentFindNext  i  ii
AudioComponentInstanceNew i ii
AudioComponentInstanceDispose i i
AudioUnitSetProperty    i  iiiiii
AudioUnitInitialize     i  i
AudioUnitUninitialize   i  i
AudioOutputUnitStart    i  i
AudioOutputUnitStop     i  i
_ZNSt15_List_node_base4swapERS_S0_ v ii

send                    i  -      C
recv                    i  -      C
sendto                  i  -      C
recvfrom                i  -      C
accept                  i  -      C
bind                    i  -      C
listen                  i  -      C
connect                 i  -      C
shutdown                i  -      C
setsockopt              i  -      C
getsockopt              i  -      C
getsockname             i  -      C
getpeername             i  -      C
select                  i  -      C
getaddrinfo             i  -      C
gethostbyname           i  -      C
select$DARWIN_EXTSN     i  -      C =h_select
inet_addr               i  i
inet_ntoa               i  i
inet_pton               i  iii
inet_ntop               i  iiii
_Block_copy             i  i      =rt_block_copy
objc_retain             i  i      =objc_retain
