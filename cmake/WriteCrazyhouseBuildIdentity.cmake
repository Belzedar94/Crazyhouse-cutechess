set(CLEAN_ROOT_COMMIT "24d4301152fb92ac442425e083a2658225f80720")
set(CLEAN_ROOT_TREE "289867c000147a84b2a48eff5ce1aa2fbd85e168")

foreach(required
	GIT_EXECUTABLE SOURCE_ROOT OUTPUT_HEADER BUILD_CONFIGURATION
	COMPILER_ID COMPILER_VERSION TARGET_SYSTEM TARGET_ARCH)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing Crazyhouse build identity input: ${required}")
	endif()
endforeach()

execute_process(
	COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_ROOT}" status --porcelain=v1
	RESULT_VARIABLE status_result
	OUTPUT_VARIABLE status_output
	ERROR_VARIABLE status_error
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT status_result EQUAL 0)
	message(FATAL_ERROR "Cannot inspect source status: ${status_error}")
endif()
if(NOT "${status_output}" STREQUAL "")
	message(FATAL_ERROR "Crazyhouse referee source is dirty; build identity refused")
endif()

execute_process(
	COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_ROOT}" rev-parse HEAD
	RESULT_VARIABLE commit_result
	OUTPUT_VARIABLE candidate_commit
	ERROR_VARIABLE commit_error
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
execute_process(
	COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_ROOT}" rev-parse "HEAD^{tree}"
	RESULT_VARIABLE tree_result
	OUTPUT_VARIABLE candidate_tree
	ERROR_VARIABLE tree_error
	OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT commit_result EQUAL 0 OR NOT tree_result EQUAL 0)
	message(FATAL_ERROR "Cannot resolve source identity: ${commit_error}${tree_error}")
endif()
string(LENGTH "${candidate_commit}" candidate_commit_length)
string(LENGTH "${candidate_tree}" candidate_tree_length)
if(NOT candidate_commit_length EQUAL 40
OR NOT candidate_tree_length EQUAL 40
OR NOT candidate_commit MATCHES "^[0-9a-f]+$"
OR NOT candidate_tree MATCHES "^[0-9a-f]+$")
	message(FATAL_ERROR "Resolved source identity is malformed")
endif()

execute_process(
	COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_ROOT}"
		merge-base --is-ancestor "${CLEAN_ROOT_COMMIT}" "${candidate_commit}"
	RESULT_VARIABLE ancestor_result
	ERROR_VARIABLE ancestor_error
)
if(NOT ancestor_result EQUAL 0)
	message(FATAL_ERROR "Clean upstream root is not an ancestor: ${ancestor_error}")
endif()

string(CONCAT header_content
"#ifndef CRAZYHOUSE_BUILD_IDENTITY_H\n"
"#define CRAZYHOUSE_BUILD_IDENTITY_H\n"
"\n"
"#define CRAZYHOUSE_CLEAN_ROOT_COMMIT \"${CLEAN_ROOT_COMMIT}\"\n"
"#define CRAZYHOUSE_CLEAN_ROOT_TREE \"${CLEAN_ROOT_TREE}\"\n"
"#define CRAZYHOUSE_CANDIDATE_COMMIT \"${candidate_commit}\"\n"
"#define CRAZYHOUSE_CANDIDATE_TREE \"${candidate_tree}\"\n"
"#define CRAZYHOUSE_BUILD_CONFIGURATION \"${BUILD_CONFIGURATION}\"\n"
"#define CRAZYHOUSE_COMPILER_ID \"${COMPILER_ID}\"\n"
"#define CRAZYHOUSE_COMPILER_VERSION \"${COMPILER_VERSION}\"\n"
"#define CRAZYHOUSE_TARGET_SYSTEM \"${TARGET_SYSTEM}\"\n"
"#define CRAZYHOUSE_TARGET_ARCH \"${TARGET_ARCH}\"\n"
"\n"
"#endif // CRAZYHOUSE_BUILD_IDENTITY_H\n")

get_filename_component(output_directory "${OUTPUT_HEADER}" DIRECTORY)
file(MAKE_DIRECTORY "${output_directory}")
set(write_header TRUE)
if(EXISTS "${OUTPUT_HEADER}")
	file(READ "${OUTPUT_HEADER}" current_header)
	if("${current_header}" STREQUAL "${header_content}")
		set(write_header FALSE)
	endif()
endif()
if(write_header)
	file(WRITE "${OUTPUT_HEADER}" "${header_content}")
endif()
