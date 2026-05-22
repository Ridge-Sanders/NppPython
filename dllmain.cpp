#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ShlObj.h>
#include <objbase.h>
#include <string>
#include <vector>
#define PY_SSIZE_T_CLEAN                    /* Define PY_SSIZE_T_CLEAN before including Python.h 
											   to ensure that Py_ssize_t is used for sizes and indices in the
											   Python C API, which is important for compatibility with
											   Python 3.x and to avoid potential issues with large data
											   structures. */
#include <Python.h>

#include "include/Notepad_plus_msgs.h"      // Include Notepad++ message definitions for plugin interactions
#include "include/Scintilla.h"              // Include Scintilla header for editor interactions


#pragma comment(lib, "User32.lib")          // Link against User32.lib for Windows API functions
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")

#define NPP_MENU_COUNT 5                    /* Number of static menu items we define in the plugin (e.g., 
											   Sample Script, CRC32 Converter, Debug Callbacks) */
#define MAX_SCRIPT_COMMANDS 64              // Maximum number of user scripts that can be added to the menu

// Structure to represent a shortcut key combination,
struct ShortcutKey {
	bool  _isCtrl;
	bool  _isAlt;
	bool  _isShift;
	UCHAR _key;
};

// Structure to represent a plugin menu item, 
// including its    name, 
//                  callback function, 
//                  command ID, 
//              and shortcut key information.
struct FuncItem {
	wchar_t      _itemName[64];
	void         (*_pFunc)();
	int          _cmdID;
	bool         _init2Check;
	ShortcutKey* _pShKey;
};

// Structure to hold Notepad++ related data, such as window handles.
struct NppData {
	HWND _nppHandle;
	HWND _scintillaMainHandle;
	HWND _scintillaSecondHandle;
};

// Structure to represent a user script and its associated menu item information
struct ScriptEntry {
	std::wstring name;
	std::wstring path;
	bool showInContextMenu;
};

HWND gNppWindow = NULL;                 // Global handle for the Notepad++ main window
HWND gScintillaWindow = NULL;           // Global handle for the main Scintilla editor window
HWND gScintillaSecondWindow = NULL;     // Global handle for the secondary Scintilla editor window (if open)

// Global list to hold plugin menu items. 
// We initialize it with a fixed size based on NPP_MENU_COUNT.
std::vector<FuncItem> gPluginMenuItems(NPP_MENU_COUNT);

// Global list to hold user scripts and their associated menu items.
std::vector<ScriptEntry> gUserScripts;
std::vector<FuncItem> gScriptMenuItems;

// Get the path to the config.ini
std::wstring GetIniPath() {

	wchar_t configDir[MAX_PATH] = { 0 };

	// Ask Notepad++ for the plugin config directory at runtime
	SendMessage(
		gNppWindow,
		NPPM_GETPLUGINSCONFIGDIR,
		MAX_PATH,
		(LPARAM)configDir
	);

	// Append our INI filename
	return std::wstring(configDir) + L"\\NppPython.ini";
}

// Get the path to the script directory
std::wstring GetScriptsPath() {

	std::wstring iniPath = GetIniPath();

	wchar_t scriptsPath[MAX_PATH] = { 0 };

	// Read ScriptsPath from [NppPython] section
	GetPrivateProfileString(
		L"NppPython",       // section
		L"ScriptsPath",     // key    
		L"C:\\Program Files\\Notepad++\\plugins\\NppPython\\scripts",                // default if not found
		scriptsPath,        // output buffer
		MAX_PATH,           // buffer size
		iniPath.c_str()     // INI file location
	);

	return std::wstring(scriptsPath);

}

// A simple test function to confirm that the Python-exposed methods are working correctly.
static void TestNppMethods() {

	// This function is just for testing purposes to confirm that the Python-exposed methods are working correctly.
	// It can be called from a menu item or during plugin initialization.
	PyRun_SimpleString(
		"import npp\n"
		"selected_text = npp.get_text()\n"
		"print(f'Selected text: {selected_text}')\n"
		"npp.replace_selection('This text was replaced by a Python script!')\n"
	);

	if (PyErr_Occurred()) {
		MessageBox(
			NULL,
			L"A Python error has occurred in TestNppMethods.",
			L"Error",
			MB_OK | MB_ICONERROR
		);
	}
}

// Function to display a folder selection dialog and set the selected path as the scripts directory in the INI file.
static void SetScriptsPath() {

	CoInitialize(NULL);

	BROWSEINFO bi = { 0 };
	bi.hwndOwner = gNppWindow;
	bi.lpszTitle = L"Select NppPython Scripts Folder";
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

	// Open the folder browser dialog
	LPITEMIDLIST pidl = SHBrowseForFolder(&bi);

	if (pidl != NULL) {

		wchar_t selectedPath[MAX_PATH] = { 0 };

		// Convert the selection to a readable path
		if (SHGetPathFromIDList(pidl, selectedPath)) {

			// Write it to our INI
			WritePrivateProfileString(
				L"NppPython",
				L"ScriptsPath",
				selectedPath,
				GetIniPath().c_str()
			);

			MessageBox(
				gNppWindow,
				(std::wstring(L"Scripts path set to:\n") + selectedPath).c_str(),
				L"NppPython",
				MB_OK | MB_ICONINFORMATION
			);
		}

		// Free the item ID list
		CoTaskMemFree(pidl);
	}

	CoUninitialize();
}

// Custom function to load and execute a Python script from a file path
static void SampleScript() {

	std::wstring scriptsDir = GetScriptsPath();

	if (scriptsDir.empty()) {
		MessageBox(
			gNppWindow,
			L"No scripts path configured.\nUse 'Set Scripts Path...' first.",
			L"NpPython",
			MB_OK | MB_ICONWARNING
		);

		return;
	}

	// Build the full script path dynamically
	std::wstring wScriptPath = scriptsDir + L"\\sample.py";

	//
	std::string scriptPath(wScriptPath.begin(), wScriptPath.end());

	// DEBUG
	MessageBox(
		gNppWindow,
		scriptsDir.empty() ? L"Path is empty!" : scriptsDir.c_str(),
		L"Scripts Dir",
		MB_OK
	);

	FILE* fp = nullptr;
	if (fopen_s(&fp, scriptPath.c_str(), "r") != 0 || !fp) {
		MessageBox(
			gNppWindow,
			L"sample.py not found in confiured scripts folder",
			L"NppPython",
			MB_OK | MB_ICONERROR
		);
	}

	fseek(fp, 0, SEEK_END);
	long fileSize = ftell(fp);
	rewind(fp);

	std::string source(fileSize, '\0');
	fread(&source[0], 1, fileSize, fp);
	fclose(fp);

	PyRun_SimpleString(source.c_str());

	if (PyErr_Occurred()) {
		PyErr_Print();
	}
}

// Another example function to demonstrate running a different 
// , e.g., a CRC32 converter
static void ConvertPlaintextToCRC32Script() {

	std::wstring scriptsDir = GetScriptsPath();

	if (scriptsDir.empty()) {
		MessageBox(
			gNppWindow,
			L"There are no scripts in the set directory.",
			L"NppPython",
			MB_OK | MB_ICONWARNING
		);
	}

	std::wstring wScriptPath = scriptsDir + L"\\crc32_converter.py";

	std::string scriptPath(wScriptPath.begin(), wScriptPath.end());
	
	FILE* fp = nullptr;

	if (fopen_s(&fp, scriptPath.c_str(), "r") != 0 || !fp) {

		MessageBox(
			NULL,
			L"Script Not Found.",
			L"NppPython",
			MB_OK | MB_ICONERROR
		);

		return;
	}

	fseek(fp, 0, SEEK_END);
	long fileSize = ftell(fp);
	rewind(fp);

	std::string source(fileSize, '\0');
	fread(&source[0], 1, fileSize, fp);
	fclose(fp);

	PyRun_SimpleString(source.c_str());

	if (PyErr_Occurred()) {
		PyErr_Print();
	}
}

// A simple function to demonstrate that menu callbacks 
// are working and that Python can execute code when called from C++
static void DebugCallBacks() {

	MessageBox(                      // Show a message box to confirm the callback is working
		NULL,
		L"Menu callback executed.",
		L"NppPython",
		MB_OK | MB_ICONINFORMATION
	);

	PyRun_SimpleString(             /* Run some simple Python code to confirm the
									   interpreter is working and can execute code from C++ */
		"import sys\n"
		"import encodings\n"
		"import ctypes\n"
		"ctypes.windll.user32.MessageBoxW(0, sys.version, 'Python', 0)\n"
	);

	if (PyErr_Occurred()) {           // Check for any Python errors and print them if they occurred
		PyErr_Print();
	}
}

// Python-exposed function to get the currently selected text in the editor.
static PyObject* npp_get_selected_text(PyObject* self, PyObject* args) {

	int which = 0; // 0 for main editor, 1 for secondary

	SendMessage(gNppWindow, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);

	// Determine which editor to target based on the current active editor
	HWND targetScintilla
		= (which == 0)
		? gScintillaWindow
		: gScintillaSecondWindow;

	if (targetScintilla) {

		// Get the length of the selected text
		SendMessage(targetScintilla, SCI_GETSELTEXT, 0, 0);

		// Allocate a buffer to hold the selected text
		std::vector<char> buffer(-1); // +1 for null terminator

		// Get the selected text into the buffer
		SendMessage(targetScintilla, SCI_GETSELTEXT, 0, (LPARAM)buffer.data());

		// Return the selected text as a Python string
		return Py_BuildValue("s", buffer.data());
	}

	Py_RETURN_NONE; // Return None if no text is selected or if an error occurs
}

// Python-exposed function to replace the current selection in the editor with the provided text.
static PyObject* npp_replace_selection(PyObject* self, PyObject* args) {

	const char* text;

	if (!PyArg_ParseTuple(args, "s", &text)) {
		return NULL; // Invalid arguments
	}

	int which = 0; // 0 for main editor, 1 for secondary

	SendMessage(gNppWindow, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);

	// Determine which editor to target based on the current active editor
	HWND targetScintilla
		= (which == 0)
		? gScintillaWindow
		: gScintillaSecondWindow;

	// Send the SCI_REPLACESEL message to the target Scintilla editor to replace the current selection with the provided text
	if (targetScintilla) {
		SendMessage(targetScintilla, SCI_REPLACESEL, 0, (LPARAM)text);
	}

	// Return None to indicate successful completion of the function
	Py_RETURN_NONE;
}

// Python-exposed function to set the text of the current editor. 
// This function can be called from Python scripts to modify the editor's content.
static PyObject* npp_editor_set_text(PyObject* self, PyObject* args) {

	const char* text;

	if (!PyArg_ParseTuple(args, "s", &text)) {
		return NULL; // Invalid arguments
	}

	int which = 0; // 0 for main editor, 1 for secondary

	SendMessage(gNppWindow, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&which);

	// Determine which editor to target based on the current active editor
	HWND targetScintilla
		= (which == 0)
		? gScintillaWindow
		: gScintillaSecondWindow;

	// Send the SCI_SETTEXT message to the target Scintilla editor to set its text
	if (targetScintilla) {
		SendMessage(targetScintilla, SCI_SETTEXT, 0, (LPARAM)text);
	}

	// Return None to indicate successful completion of the function
	Py_RETURN_NONE;
}

// Define the methods that will be exposed to Python. 
// Each entry corresponds to a function that can be called from Python scripts.
static PyMethodDef NppMethods[] = {

		// Overwrite the entire document with the provided string
	{	"editor_set_text",
		npp_editor_set_text,
		METH_VARARGS,
		"Overwrites document with string."},
	
		// Replace the current selection with the provided string
	{	"replace_selection",
		npp_replace_selection,
		METH_VARARGS,
		"Replaces current selection with string."},

		// Get the currently selected text in the editor
	{	"get_text",
		npp_get_selected_text,
		METH_VARARGS,
		"Gets the selected text."},

		// Sentinel value to indicate the end of the method definitions
	{	NULL,
		NULL,
		0,
		NULL}
};

// Define the module that will be imported in Python.
static struct PyModuleDef nppModuleDef = {
	PyModuleDef_HEAD_INIT,
	"npp", "Notepad++ Python Integration", -1, NppMethods
};

// Initialization function for the Python module. This is called when the module is imported in Python.
PyMODINIT_FUNC PyInit_npp(void) {
	return PyModule_Create(&nppModuleDef);
}

// Notepad++ plugin entry points. These functions are called 
// by Notepad++ to interact with the plugin.
extern "C" {

	// This function is called by Notepad++ to provide the plugin with necessary information, 
	// such as window handles. We also initialize the Python interpreter here.
	__declspec(dllexport) void setInfo(NppData data) {

		gNppWindow = data._nppHandle;
		gScintillaWindow = data._scintillaMainHandle;
		gScintillaSecondWindow = data._scintillaSecondHandle;

		// Initialize Python interpreter
		if (PyImport_AppendInittab("npp", PyInit_npp) == -1) {
			MessageBox(
				NULL,
				L"Failed to register npp module.",
				L"Python",
				MB_OK | MB_ICONERROR
			);
		}

		PyStatus status; // For checking Python initialization status
		PyConfig config; // Python configuration struct

		// Set DLL directory to Python installation to ensure it can find the Python DLLs
		SetDllDirectory(L"C:\\Users\\ridge\\AppData\\Local\\Programs\\Python\\Python314");

		PyConfig_InitPythonConfig(&config);

		// Set program name for better error messages and module resolution
		status = PyConfig_SetString(&config, &config.program_name, L"NppPython");

		// if setting program name fails, bail
		if (PyStatus_Exception(status)) {
			MessageBox(
				NULL,
				L"Failed to set Python configuration!",
				L"Error",
				MB_OK | MB_ICONERROR
			);
			return;
		}

		// Set Python home to ensure it can find the standard library
		status = PyConfig_SetString(&config, &config.home, L"C:\\Users\\ridge\\AppData\\Local\\Programs\\Python\\Python314");

		// If setting Python home fails, bail
		if (PyStatus_Exception(status)) {
			MessageBox(
				NULL,
				L"Failed to set Python home!",
				L"Error",
				MB_OK | MB_ICONERROR
			);
			return;
		}

		config.site_import = 1; // Ensure site module is imported to set up sys.path

		// Initialize Python with the configured settings
		status = Py_InitializeFromConfig(&config);

		// If Python initialization fails, bail
		if (PyStatus_Exception(status)) {
			MessageBox(
				NULL,
				L"Failed to initialize Python interpreter!",
				L"Error",
				MB_OK | MB_ICONERROR
			);
			return;
		}

		PyConfig_Clear(&config); // Clean up config after initialization

		// Test Python initialization and module import
		PyRun_SimpleString(
			"import sys\n"
			"sys.path.append(r'C:\\Program Files\\Notepad++\\plugins\\NppPython\\scripts')\n"
			"print(sys.version)\n"
			"print(sys.path)\n"
			"print('NppPython plugin initialized successfully.')\n"
		);

		if (PyErr_Occurred()) {
			MessageBox(
				NULL,
				L"A Python error has occurred.",
				L"Error",
				MB_OK | MB_ICONERROR
			);
		}
	}

	// This function is called by Notepad++ to retrieve the plugin's name.
	__declspec(dllexport) const wchar_t* getName() {
		return L"NppPython (3.14+)";
	}

	// This function is called by Notepad++ to retrieve the plugin's menu items.
	__declspec(dllexport) FuncItem* getFuncsArray(int* nbFunc) {

		*nbFunc = NPP_MENU_COUNT;

		// Sample Scripts
		wcscpy_s(gPluginMenuItems[0]._itemName, L"Sample Script");

		gPluginMenuItems[0]._pFunc = SampleScript;
		gPluginMenuItems[0]._init2Check = false;
		gPluginMenuItems[0]._pShKey = nullptr;

		// Convert to CRC32
		wcscpy_s(gPluginMenuItems[1]._itemName, L"Plaintext -> CRC32");

		gPluginMenuItems[1]._pFunc = ConvertPlaintextToCRC32Script;
		gPluginMenuItems[1]._init2Check = false;
		gPluginMenuItems[1]._pShKey = nullptr;

		// Debug Callbacks
		wcscpy_s(gPluginMenuItems[2]._itemName, L"Debug Callbacks");

		gPluginMenuItems[2]._pFunc = DebugCallBacks;
		gPluginMenuItems[2]._init2Check = false;
		gPluginMenuItems[2]._pShKey = nullptr;

		// Rest Notepad Methods
		wcscpy_s(gPluginMenuItems[3]._itemName, L"Test Notepad Method");

		gPluginMenuItems[3]._pFunc = TestNppMethods;
		gPluginMenuItems[3]._init2Check = false;
		gPluginMenuItems[3]._pShKey = nullptr;

		// Set Scripts
		wcscpy_s(gPluginMenuItems[4]._itemName, L"Set Scripts Path");

		gPluginMenuItems[4]._pFunc = SetScriptsPath;
		gPluginMenuItems[4]._init2Check = false;
		gPluginMenuItems[4]._pShKey = nullptr;

		return gPluginMenuItems.data();
	}

	// This function is called by Notepad++ to handle notifications. For simplicity, we do nothing here.
	__declspec(dllexport) void beNotified(void* notification) {
		//TODO: Handle Notepad++ notifications if needed (e.g., file open, save, etc.)s
	}

	// This function is called by Notepad++ to process messages. For simplicity, we just return TRUE here.
	__declspec(dllexport) LRESULT messageProc(UINT Message, WPARAM wParam, LPARAM lParam) {
		return TRUE;
	}

	// This function indicates that the plugin supports Unicode.
	__declspec(dllexport) BOOL isUnicode() {
		return TRUE;
	}
}

// This function is called when the DLL is unloaded. 
// We use it to finalize the Python interpreter if it was initialized.
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {

	//  if (reason == DLL_PROCESS_DETACH && Py_IsInitialized()) {

	//      Py_Finalize();

		  //if (PyErr_Occurred()) {
		  //	PyErr_Print();
		  //}

	//  }

	return TRUE;
}