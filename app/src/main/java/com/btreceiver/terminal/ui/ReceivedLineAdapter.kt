package com.btreceiver.terminal.ui

import android.view.LayoutInflater
import android.view.ViewGroup
import androidx.recyclerview.widget.RecyclerView
import com.btreceiver.terminal.databinding.ItemReceivedLineBinding

/**
 * Renders the live-decoded receive buffer as one row per line. Only the last
 * row is ever mutated in place (the in-progress line); everything before it
 * is append-only, so updates use targeted notifyItem* calls instead of a
 * full [notifyDataSetChanged] on every incoming chunk.
 */
class ReceivedLineAdapter : RecyclerView.Adapter<ReceivedLineAdapter.ViewHolder>() {

    private val lines = mutableListOf<String>()

    fun submit(newLines: List<String>) {
        val oldSize = lines.size
        val newSize = newLines.size
        when {
            newSize == oldSize -> {
                if (newSize > 0 && lines[newSize - 1] != newLines[newSize - 1]) {
                    lines[newSize - 1] = newLines[newSize - 1]
                    notifyItemChanged(newSize - 1)
                }
            }

            newSize > oldSize -> {
                if (oldSize > 0 && lines[oldSize - 1] != newLines[oldSize - 1]) {
                    lines[oldSize - 1] = newLines[oldSize - 1]
                    notifyItemChanged(oldSize - 1)
                }
                for (i in oldSize until newSize) {
                    lines.add(newLines[i])
                }
                notifyItemRangeInserted(oldSize, newSize - oldSize)
            }

            else -> {
                // Only expected to shrink on "clear".
                lines.clear()
                lines.addAll(newLines)
                notifyDataSetChanged()
            }
        }
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): ViewHolder {
        val binding = ItemReceivedLineBinding.inflate(
            LayoutInflater.from(parent.context),
            parent,
            false
        )
        return ViewHolder(binding)
    }

    override fun onBindViewHolder(holder: ViewHolder, position: Int) {
        holder.bind(lines[position])
    }

    override fun getItemCount(): Int = lines.size

    class ViewHolder(private val binding: ItemReceivedLineBinding) :
        RecyclerView.ViewHolder(binding.root) {
        fun bind(line: String) {
            binding.lineText.text = line
        }
    }
}
