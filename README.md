# Secure File Manager

A robust C++ file manager built with **Qt** and **CMake** that satisfies the core requirements for the Secure Software Development laboratory course. It implements a user authentication layer, a dynamic chroot-style directory sandbox jail, background transactional audit logging via a serverless **SQLite** relational database, and secure JSON/XML data serialization routines.

---

## 🏗️ Architectural Core Features

1. **System Storage Dashboard:** Custom popup overlay module mapping system-mounted drives with real-time `QFileSystemWatcher` live-plug event hooks.
2. **Dynamic Chroot Jail Sandbox:** A path guardrail system utilizing `QDir::cleanPath()` string validation. It binds authenticated operators securely to their respective system folder (e.g., `/home/user1`) and strips away unauthorized parent traversal loops (`../`).
3. **Relational Audit Ledger:** Zero-Trust parameter-bound prepared queries logging operational transactions (`create`, `modify`, `delete`) to an SQLite tracking layout.
4. **Session Snapshot Serialization (Requirement 3):** Generates securely structure-checked metadata dumps using `QJsonDocument` structures and stream-compiled XML schema documents through `QXmlStreamWriter`.

---

## 📋 System Prerequisites

SQLite works as an integrated, serverless database driver library embedded straight inside your application compilation. However, to compile the graphical components and target database linking plugins on your machine, you must initialize your system's developer toolchains.

Open your terminal window and run the following command to install the required development kits:

```bash
sudo apt update
sudo apt install -y build-essential cmake qt6-base-dev qt6-sql-sqlite sqlite3 libsqlite3-dev
```
*(Note: If your system environment uses older packages configurations, swap `qt6-base-dev qt6-sql-sqlite` out for `qt5-default libqt5sql5-sqlite` instead).*

---

## 🛠️ How to Compile and Build

Follow these standard, multi-platform CMake compilation sequences to safely build the binaries without risking repository tracking leaks:

```bash
# 1. Clone the repository from GitHub
git clone https://github.com
cd secure-file-manager

# 2. Configure the project parameters and generate the build tree cached folders
cmake -B build -S .

# 3. Compile the source code into a standalone production executable
cmake --build build
```

---

## 🚀 Running the Application

Once compilation completes successfully, your production-ready file manager executable will live inside your new `build/` directory structure. 

### Launching the Program
Execute the compiled binary straight from the command line:
```bash
./build/file-manager
```

### Initial Seed Credentials
The application's entry-point engine automatically detects empty database environments and seeds two separate diagnostic testing profiles on the first run. Paste either combination into the secure login window prompt:

| Target Username | Testing Password | Automated Sandbox Security Range Boundary |
| :--- | :--- | :--- |
| **`user1`** | `password` | Locked securely inside layout path: `/home/user1` |
| **`user2`** | `password123` | Locked securely inside layout path: `/home/user2` |

---

## 🖥️ Making it a Real Application (Desktop Shortcut Symlink)

To turn your compiled repository into a global application that can launch from any location or folder path in your terminal without modifying any source files, construct a local symbolic link shortcut using your shell utility framework:

```bash
mkdir -p ~/.local/bin
ln -s \$(pwd)/build/file-manager ~/.local/bin/file-manager
```

Close your terminal, open a fresh command prompt tab, and type:
```bash
file-manager
```

---

## 🔍 Database Inspection & Debugging

The backend database records transactions to a local ledger file named `file_manager_db.sqlite` generated right inside your user home context structure. You can examine this auditing history on-the-fly via the terminal using the native command-line client utility:

```bash
sqlite3 ~/file_manager_db.sqlite
```

Once inside the interactive environment, input these configuration scripts to layout logs cleanly onto columns:
```sql
sqlite> .headers on
sqlite> .mode table
sqlite> SELECT * FROM Users;
sqlite> SELECT * FROM Operations;
sqlite> .exit
```
